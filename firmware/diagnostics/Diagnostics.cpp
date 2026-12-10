// Circuit Canyon VehicleLab | Diagnostics.cpp | 0.2.0
// Added SAE Mode 02/03/04/06/07/09/0A and simulated ECM/TCM faults.
#include "Diagnostics.h"
#include "Obd2.h"
#include "../can/GenericProfile.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace vl {
namespace {
constexpr unsigned slot(Ecu ecu) { return static_cast<unsigned>(ecu); }
constexpr unsigned ecuCount = slot(Ecu::Count);
constexpr IsoTpAddress addresses[] = {
    {generic::ecmRequestId, generic::ecmResponseId},
    {generic::tcmRequestId, generic::tcmResponseId}
};

constexpr uint32_t faultBit(Fault fault) { return 1UL << static_cast<unsigned>(fault); }
struct Preset { const char* code; Ecu ecu; };
constexpr Preset presets[] = {
    {"P0300", Ecu::ECM}, {"P0118", Ecu::ECM}, {"P0128", Ecu::ECM},
    {"P0562", Ecu::ECM}, {"P0171", Ecu::ECM}, {"P0420", Ecu::ECM},
    {"U0100", Ecu::TCM}, {"U0101", Ecu::ECM}
};

unsigned countDtc(const EcuDiagnostics& ecu, uint8_t flag) {
    unsigned count = 0;
    for (const auto& dtc : ecu.dtcs) if (dtc.flags & flag) ++count;
    return count;
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

void append16(DiagnosticPdu& pdu, uint16_t value) {
    pdu.bytes[pdu.size++] = value >> 8;
    pdu.bytes[pdu.size++] = value;
}
}

bool parseDtc(const char* text, uint16_t& code) {
    if (!text || std::strlen(text) != 5 || text[1] < '0' || text[1] > '3') return false;
    const char families[] = "PCBU";
    const char* family = std::strchr(families, text[0]);
    if (!family) return false;
    unsigned result = (family - families) * 4 + text[1] - '0';
    for (unsigned i = 2; i < 5; ++i) {
        const int digit = hexDigit(text[i]);
        if (digit < 0) return false;
        result = result * 16 + digit;
    }
    code = result;
    return code != 0;
}

void formatDtc(uint16_t code, char (&text)[6]) {
    constexpr char families[] = "PCBU", hex[] = "0123456789ABCDEF";
    text[0] = families[code >> 14];
    text[1] = hex[(code >> 12) & 3];
    text[2] = hex[(code >> 8) & 15];
    text[3] = hex[(code >> 4) & 15];
    text[4] = hex[code & 15];
    text[5] = 0;
}

bool validVin(const char* text) {
    if (!text || std::strlen(text) != 17) return false;
    for (unsigned i = 0; i < 17; ++i) {
        const char c = text[i];
        const bool number = c >= '0' && c <= '9';
        const bool letter = c >= 'A' && c <= 'Z' && c != 'I' && c != 'O' && c != 'Q';
        if (!number && !letter) return false;
    }
    return true;
}

Diagnostics::Diagnostics() : transports_{IsoTp(addresses[0]), IsoTp(addresses[1])} {
    std::copy_n(generic::vin, sizeof(status_.vin), status_.vin);
}

bool Diagnostics::active(Fault fault) const { return status_.faults & faultBit(fault); }

VehicleState Diagnostics::effective(const VehicleState& state, uint64_t now) const {
    auto result = state;
    result.mil = state.mil || countDtc(status_.ecus[slot(Ecu::ECM)], Stored) != 0 ||
                 countDtc(status_.ecus[slot(Ecu::TCM)], Stored) != 0;
    if (active(Fault::Misfire) && now % 480000 < 120000) {
        result.rpm *= 0.82f;
        result.engine_load_pct *= 0.8f;
    }
    if (active(Fault::CoolantCircuit)) result.coolant_c = -40;
    if (active(Fault::Warmup)) result.coolant_c = std::min(result.coolant_c, 65.0f);
    if (active(Fault::LowVoltage)) result.battery_v = std::min(result.battery_v, 10.5f);
    return result;
}

bool Diagnostics::add(Ecu ecu, uint16_t code, uint8_t flags, const VehicleState& state) {
    auto& memory = status_.ecus[slot(ecu)];
    auto item = std::find_if(memory.dtcs.begin(), memory.dtcs.end(), [code](auto dtc) { return dtc.code == code; });
    if (item == memory.dtcs.end()) {
        item = std::find_if(memory.dtcs.begin(), memory.dtcs.end(), [](auto dtc) { return !dtc.flags; });
    }
    if (item == memory.dtcs.end()) return false;
    if ((flags & Stored) && !memory.freeze.code) {
        memory.freeze = {code, state};
    }
    item->code = code;
    item->flags |= flags;
    return true;
}

void Diagnostics::clear(Ecu ecu, VehicleState& manual, uint64_t now) {
    auto& memory = status_.ecus[slot(ecu)];
    for (auto& dtc : memory.dtcs) {
        dtc.flags &= Permanent;
        if (!dtc.flags) dtc = {};
    }
    memory.freeze = {};
    if (ecu == Ecu::ECM) {
        status_.continuousComplete = status_.otherComplete = 0;
        manual.mil = false;
    }
    record(ecu, DiagEvent::Clear, 0, nullptr, 0, now);
}

bool Diagnostics::command(const DiagCommand& cmd, VehicleState& manual, uint64_t now) {
    if (slot(cmd.ecu) >= ecuCount) return false;
    auto& memory = status_.ecus[slot(cmd.ecu)];
    switch (cmd.action) {
        case DiagAction::Add:
            return cmd.code && cmd.value && !(cmd.value & ~7) &&
                   add(cmd.ecu, cmd.code, cmd.value, effective(manual, now));
        case DiagAction::Clear:
            clear(cmd.ecu, manual, now);
            return true;
        case DiagAction::Remove:
            for (auto& dtc : memory.dtcs) {
                if (dtc.code != cmd.code || !dtc.flags) continue;
                if (memory.freeze.code == dtc.code) memory.freeze = {};
                dtc = {};
                return true;
            }
            return false;
        case DiagAction::Readiness:
            if ((cmd.value & ~readinessContinuous) || (cmd.index & ~readinessOther)) return false;
            status_.continuousComplete = cmd.value;
            status_.otherComplete = cmd.index;
            return true;
        case DiagAction::Link:
            if (cmd.value > static_cast<uint8_t>(LinkMode::Intermittent)) return false;
            memory.link = static_cast<LinkMode>(cmd.value);
            updateLinks(now);
            return true;
        case DiagAction::Fault: {
            if (cmd.index >= static_cast<uint8_t>(Fault::Count)) return false;
            const auto fault = static_cast<Fault>(cmd.index);
            if (active(fault) == cmd.enabled) return true;
            const uint32_t before = status_.faults;
            status_.faults ^= faultBit(fault);
            if (cmd.enabled && cmd.index < std::size(presets)) {
                const auto& preset = presets[cmd.index];
                uint16_t code = 0;
                parseDtc(preset.code, code);
                if (!add(preset.ecu, code, Stored, effective(manual, now))) {
                    status_.faults = before;
                    return false;
                }
            }
            if (cmd.enabled && fault == Fault::Catalyst) status_.otherComplete |= 1;
            if (cmd.enabled && fault == Fault::FrozenEngine) frozenRpm_ = std::lround(effective(manual, now).rpm * 4);
            updateLinks(now);
            const uint8_t details[] = {cmd.index, cmd.enabled};
            record(cmd.ecu, DiagEvent::FaultChange, 0, details, sizeof(details), now);
            return true;
        }
        case DiagAction::Options:
            if (!validVin(cmd.vin)) return false;
            std::copy_n(cmd.vin, sizeof(status_.vin), status_.vin);
            status_.padding = cmd.padding;
            return true;
    }
    return false;
}

void Diagnostics::record(Ecu ecu, DiagEvent event, uint32_t id, const uint8_t* data,
                         uint8_t length, uint64_t now) {
    auto& item = log_.entries[log_.next];
    item = {};
    item.timeUs = now;
    item.event = event;
    item.ecu = ecu;
    item.id = id;
    item.length = std::min<uint8_t>(length, sizeof(item.bytes));
    if (item.length) std::copy_n(data, item.length, item.bytes);
    log_.next = (log_.next + 1) % log_.entries.size();
    if (log_.count < log_.entries.size()) ++log_.count;
}

bool Diagnostics::respond(Ecu ecu, bool functional, const DiagnosticPdu& request,
                          VehicleState& manual, uint64_t now, DiagnosticPdu& reply) {
    const uint8_t service = request.bytes[0];
    const uint8_t pid = request.bytes[1];
    const auto& memory = status_.ecus[slot(ecu)];
    const bool engine = ecu == Ecu::ECM;
    const auto set = engine ? PidSet::Current : PidSet::Transmission;
    reply.bytes[0] = service + 0x40;
    reply.bytes[1] = pid;
    switch (service) {
        case 0x01: {
            if (request.size != 2 || (!engine && functional)) return false;
            const auto state = effective(manual, now);
            const auto count = encodeObdPid(pid, state, reply.bytes.data() + 2, set);
            if (!count) return false;
            reply.size = 2 + count;
            if (pid == 1) {
                reply.bytes[2] |= countDtc(memory, Stored);
                reply.bytes[3] = readinessContinuous | ((readinessContinuous & ~status_.continuousComplete) << 4);
                reply.bytes[4] = readinessOther;
                reply.bytes[5] = readinessOther & ~status_.otherComplete;
            }
            return true;
        }
        case 0x02: {
            if (request.size != 3 || request.bytes[2] != 0 || (!engine && functional)) return false;
            reply.bytes[2] = 0;
            if (pid == 2) {
                reply.size = 3;
                append16(reply, memory.freeze.code);
                return true;
            }
            const bool bitmap = pid == 0 || pid == 0x20 || pid == 0x40;
            if (!bitmap && !memory.freeze.code) return false;
            const auto count = encodeObdPid(pid, memory.freeze.vehicle, reply.bytes.data() + 3,
                                           engine ? PidSet::Freeze : set);
            if (!count) return false;
            if (!engine && pid == 0) reply.bytes[3] |= 0x40;
            reply.size = 3 + count;
            return true;
        }
        case 0x03:
        case 0x07:
        case 0x0a: {
            if (request.size != 1) return false;
            const uint8_t flag = service == 3 ? Stored : service == 7 ? Pending : Permanent;
            reply.size = 2;
            reply.bytes[1] = countDtc(memory, flag);
            for (auto dtc : memory.dtcs) if (dtc.flags & flag) append16(reply, dtc.code);
            return true;
        }
        case 0x04:
            if (request.size != 1) return false;
            clear(ecu, manual, now);
            reply.size = 1;
            return true;
        case 0x06:
            if (!engine || request.size != 2) return false;
            if (pid == 0 || pid == 0x20) {
                reply.size = 6;
                reply.bytes[pid == 0 ? 5 : 2] = pid == 0 ? 1 : 0x80;
                return true;
            }
            if (pid != 0x21 || !(status_.otherComplete & 1)) return false;
            reply.bytes[2] = 0x80; // Simulator-defined test for catalyst bank 1.
            reply.bytes[3] = 0x24; // Count with factor 1.
            reply.size = 4;
            append16(reply, active(Fault::Catalyst) ? 220 : 100);
            append16(reply, 0);
            append16(reply, 200);
            return true;
        case 0x09:
            if (!engine || request.size != 2) return false;
            if (pid == 0) {
                reply.size = 6;
                reply.bytes[2] = 0x40; // VIN is info type 02.
                return true;
            }
            if (pid != 2) return false;
            reply.size = 20;
            reply.bytes[2] = 1;
            std::copy_n(status_.vin, 17, reply.bytes.begin() + 3);
            return true;
        default: return false;
    }
}

void Diagnostics::ingest(const Frame& frame, VehicleState& manual, uint64_t now) {
    if (frame.channel != generic::obdChannel || frame.extended || frame.remote || frame.fd) return;
    const bool functional = frame.id == generic::functionalId;
    for (unsigned i = 0; i < ecuCount; ++i) {
        if ((!functional && frame.id != addresses[i].physical) || !status_.ecus[i].online) continue;
        const auto ecu = static_cast<Ecu>(i);
        DiagnosticPdu input, output;
        auto& transport = transports_[i];
        if (!transport.receive(frame, functional, now, input) || transport.busy()) continue;
        if (functional && ecu == Ecu::TCM && input.bytes[0] != 3 && input.bytes[0] != 4 &&
            input.bytes[0] != 7 && input.bytes[0] != 0x0a) continue;
        record(ecu, DiagEvent::Request, frame.id, input.bytes.data(), input.size, now);
        if (respond(ecu, functional, input, manual, now, output)) transport.reply(output, now);
        else record(ecu, DiagEvent::Unsupported, frame.id, input.bytes.data(), input.size, now);
    }
}

bool Diagnostics::next(uint64_t now, Frame& frame, Ecu& ecu) {
    for (unsigned i = 0; i < ecuCount; ++i) {
        transports_[i].tick(now);
        if (status_.ecus[i].online && transports_[i].nextFrame(generic::obdChannel, status_.padding, now, frame)) {
            ecu = static_cast<Ecu>(i);
            return true;
        }
    }
    return false;
}

void Diagnostics::submitted(Ecu ecu, const Frame& frame) { transports_[slot(ecu)].submitted(frame); }

void Diagnostics::confirmed(Ecu ecu, const Frame& frame, bool sent, uint64_t now) {
    transports_[slot(ecu)].confirmed(sent, now);
    record(ecu, sent ? DiagEvent::Response : DiagEvent::TxFailed, frame.id, frame.data, frame.dlc, now);
}

void Diagnostics::resetTransport() {
    for (auto& transport : transports_) transport.reset();
}

void Diagnostics::updateLinks(uint64_t now) {
    for (unsigned i = 0; i < ecuCount; ++i) {
        auto& memory = status_.ecus[i];
        const auto dropout = i == 0 ? Fault::EcmLost : Fault::TcmLost;
        const bool good = memory.link == LinkMode::Online ||
                          (memory.link == LinkMode::Intermittent && now % 1000000 < 500000);
        const bool online = good && !active(dropout);
        if (memory.online && !online) transports_[i].reset();
        memory.online = online;
    }
}

bool Diagnostics::broadcastOnline(const Frame& frame) const {
    if (frame.channel != generic::obdChannel || frame.extended) return true;
    switch (frame.id) {
        case 0x100:
        case 0x130:
        case 0x131: return status_.ecus[slot(Ecu::ECM)].online;
        case 0x120: return status_.ecus[slot(Ecu::TCM)].online;
        default: return true;
    }
}

bool Diagnostics::shapeEngine(Frame& frame, uint64_t& release, uint64_t now) const {
    if (frame.id != 0x100 || frame.channel != generic::obdChannel || frame.extended) return true;
    if (active(Fault::MissingEngine)) return false;
    if (active(Fault::DelayedEngine)) release += 4000;
    if (active(Fault::JitterEngine)) release += now / 10000 % 2 ? 1800 : 900;
    if (active(Fault::FrozenEngine)) {
        frame.data[0] = frozenRpm_;
        frame.data[1] = frozenRpm_ >> 8;
    }
    if (active(Fault::BadCounter)) frame.data[6] ^= 0x08;
    if (active(Fault::FrozenEngine) || active(Fault::BadCounter)) {
        uint8_t checksum = (frame.id & 0xff) + (frame.id >> 8);
        for (unsigned i = 0; i < 7; ++i) checksum += frame.data[i];
        frame.data[7] = checksum;
    }
    if (active(Fault::BadChecksum)) frame.data[7] ^= 0xff;
    return true;
}
}
