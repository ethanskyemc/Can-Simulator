// Circuit Canyon VehicleLab | DiagnosticApi.cpp | 0.2.0
// Added bounded diagnostic snapshots and validated operator commands.
#include "DiagnosticApi.h"
#include "../diagnostics/Obd2.h"
#include "../can/GenericProfile.h"
#include <cstring>

namespace vl {
namespace {
constexpr const char* ecuNames[] = {"ECM", "TCM"};
constexpr const char* links[] = {"online", "offline", "intermittent"};
constexpr const char* events[] = {"request", "response", "tx_failed", "unsupported", "fault_change", "clear"};
constexpr uint32_t requests[] = {generic::ecmRequestId, generic::tcmRequestId};
constexpr uint32_t responses[] = {generic::ecmResponseId, generic::tcmResponseId};

void freezeJson(JsonObject freeze, const FreezeFrame& data) {
    char code[6];
    formatDtc(data.code, code);
    freeze["code"] = code;
    const auto& state = data.vehicle;
    freeze["rpm"] = state.rpm;
    freeze["speed_kmh"] = state.speed_kmh;
    freeze["coolant_c"] = state.coolant_c;
    freeze["fuel_pct"] = state.fuel_pct;
    freeze["throttle_pct"] = state.throttle_pct;
    freeze["oil_temp_c"] = state.oil_temp_c;
    freeze["battery_v"] = state.battery_v;
}

bool readEcu(JsonObjectConst input, DiagCommand& command) {
    const char* name = input["ecu"] | "";
    if (!std::strcmp(name, "ECM")) command.ecu = Ecu::ECM;
    else if (!std::strcmp(name, "TCM")) command.ecu = Ecu::TCM;
    else return false;
    return true;
}
}

void writeDiagnostics(JsonDocument& output, const Snapshot& snap) {
    const auto status = diagnosticStatus();
    output["vin"] = static_cast<const char*>(status.vin);
    output["channel"] = generic::obdChannel;
    output["functional_id"] = generic::functionalId;
    output["armed"] = snap.armed;
    output["mil"] = snap.vehicle.mil;
    output["faults"] = status.faults;
    auto padding = output["padding"].to<JsonObject>();
    padding["enabled"] = status.padding.enabled;
    padding["byte"] = status.padding.byte;
    auto readiness = output["readiness"].to<JsonObject>();
    readiness["continuous_supported"] = readinessContinuous;
    readiness["other_supported"] = readinessOther;
    readiness["continuous_complete"] = status.continuousComplete;
    readiness["other_complete"] = status.otherComplete;
    auto ecus = output["ecus"].to<JsonArray>();
    for (unsigned i = 0; i < status.ecus.size(); ++i) {
        const auto& ecu = status.ecus[i];
        auto item = ecus.add<JsonObject>();
        item["name"] = ecuNames[i];
        item["request_id"] = requests[i];
        item["response_id"] = responses[i];
        item["link"] = links[static_cast<unsigned>(ecu.link)];
        item["online"] = ecu.online;
        auto dtcs = item["dtcs"].to<JsonArray>();
        for (const auto& dtc : ecu.dtcs) {
            if (!dtc.flags) continue;
            char code[6];
            formatDtc(dtc.code, code);
            auto entry = dtcs.add<JsonObject>();
            entry["code"] = code;
            entry["flags"] = dtc.flags;
        }
        if (ecu.freeze.code) freezeJson(item["freeze_frame"].to<JsonObject>(), ecu.freeze);
        else item["freeze_frame"] = nullptr;
    }

    constexpr uint8_t pids[] = {0x04, 0x05, 0x0c, 0x0d, 0x11, 0x2f, 0x42, 0x49, 0x5c};
    auto values = output["pids"].to<JsonArray>();
    for (auto pid : pids) {
        uint8_t raw[4]{};
        const auto size = encodeObdPid(pid, snap.vehicle, raw, PidSet::Current);
        auto row = values.add<JsonArray>();
        row.add(pid);
        for (uint8_t i = 0; i < size; ++i) row.add(raw[i]);
    }
}

void writeDiagnosticLog(JsonDocument& output) {
    const auto log = diagnosticLog();
    auto entries = output.to<JsonArray>();
    for (unsigned i = 0; i < log.count; ++i) {
        const auto index = (log.next + log.entries.size() - 1 - i) % log.entries.size();
        const auto& entry = log.entries[index];
        auto row = entries.add<JsonArray>();
        row.add(entry.timeUs);
        row.add(ecuNames[static_cast<unsigned>(entry.ecu)]);
        row.add(events[static_cast<unsigned>(entry.event)]);
        row.add(entry.id);
        auto bytes = row.add<JsonArray>();
        for (unsigned j = 0; j < entry.length; ++j) bytes.add(entry.bytes[j]);
    }
}

bool readDiagnosticCommand(JsonObjectConst input, DiagCommand& command) {
    const char* action = input["action"] | "";
    if (!std::strcmp(action, "add") || !std::strcmp(action, "remove")) {
        if (!readEcu(input, command) || !parseDtc(input["code"] | "", command.code)) return false;
        if (!std::strcmp(action, "remove")) {
            command.action = DiagAction::Remove;
            return true;
        }
        if (!input["flags"].is<uint8_t>()) return false;
        command.action = DiagAction::Add;
        command.value = input["flags"].as<uint8_t>();
        return command.value && !(command.value & ~7);
    }
    if (!std::strcmp(action, "clear")) {
        command.action = DiagAction::Clear;
        return readEcu(input, command);
    }
    if (!std::strcmp(action, "readiness")) {
        if (!input["continuous"].is<uint8_t>() || !input["other"].is<uint8_t>()) return false;
        command.action = DiagAction::Readiness;
        command.value = input["continuous"].as<uint8_t>();
        command.index = input["other"].as<uint8_t>();
        return !(command.value & ~readinessContinuous) && !(command.index & ~readinessOther);
    }
    if (!std::strcmp(action, "link")) {
        if (!readEcu(input, command)) return false;
        const char* link = input["mode"] | "";
        for (unsigned i = 0; i < std::size(links); ++i) {
            if (std::strcmp(link, links[i])) continue;
            command.action = DiagAction::Link;
            command.value = i;
            return true;
        }
        return false;
    }
    if (!std::strcmp(action, "fault")) {
        if (!input["index"].is<uint8_t>() || !input["enabled"].is<bool>()) return false;
        command.action = DiagAction::Fault;
        command.index = input["index"].as<uint8_t>();
        command.enabled = input["enabled"].as<bool>();
        return command.index < static_cast<uint8_t>(Fault::Count);
    }
    if (!std::strcmp(action, "options")) {
        const char* vin = input["vin"] | "";
        if (!validVin(vin) || !input["padded"].is<bool>() || !input["pad_byte"].is<uint8_t>()) return false;
        command.action = DiagAction::Options;
        command.padding = {input["padded"].as<bool>(), input["pad_byte"].as<uint8_t>()};
        std::memcpy(command.vin, vin, sizeof(command.vin));
        return true;
    }
    return false;
}
}
