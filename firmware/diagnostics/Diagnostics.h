// Circuit Canyon VehicleLab | Diagnostics.h | 0.2.0
// Added OBD endpoints, diagnostic memory, bounded logs and bench fault controls.
#pragma once
#include "IsoTp.h"
#include "../simulation/VehicleState.h"

namespace vl {
enum class Ecu : uint8_t { ECM, TCM, Count };
enum class LinkMode : uint8_t { Online, Offline, Intermittent };
enum DtcMask : uint8_t { Stored = 1, Pending = 2, Permanent = 4 };
enum class Fault : uint8_t {
    Misfire, CoolantCircuit, Warmup, LowVoltage, Lean, Catalyst, EcmLost, TcmLost,
    MissingEngine, DelayedEngine, FrozenEngine, BadChecksum, BadCounter, JitterEngine, Count
};
enum class DiagAction : uint8_t { Add, Clear, Remove, Readiness, Link, Fault, Options };

struct DiagCommand {
    DiagAction action{};
    Ecu ecu{};
    uint16_t code = 0;
    uint8_t value = 0;
    uint8_t index = 0;
    bool enabled = false;
    IsoTpPadding padding{};
    char vin[18]{};
};

struct Dtc { uint16_t code = 0; uint8_t flags = 0; };
struct FreezeFrame {
    uint16_t code = 0;
    VehicleState vehicle{};
};
struct EcuDiagnostics {
    std::array<Dtc, 16> dtcs{};
    FreezeFrame freeze{};
    LinkMode link = LinkMode::Online;
    bool online = true;
};

constexpr uint8_t readinessContinuous = 0x07;
constexpr uint8_t readinessOther = 0x21;
struct DiagnosticStatus {
    std::array<EcuDiagnostics, static_cast<unsigned>(Ecu::Count)> ecus{};
    uint32_t faults = 0;
    uint8_t continuousComplete = 0, otherComplete = 0;
    IsoTpPadding padding{};
    char vin[18]{};
};

enum class DiagEvent : uint8_t { Request, Response, TxFailed, Unsupported, FaultChange, Clear };
struct DiagnosticLogEntry {
    uint64_t timeUs = 0;
    uint32_t id = 0;
    DiagEvent event{};
    Ecu ecu{};
    uint8_t length = 0, bytes[8]{};
};
struct DiagnosticLog {
    std::array<DiagnosticLogEntry, 24> entries{};
    uint8_t next = 0, count = 0;
};

bool parseDtc(const char* text, uint16_t& code);
void formatDtc(uint16_t code, char (&text)[6]);
bool validVin(const char* text);

class Diagnostics {
public:
    Diagnostics();
    VehicleState effective(const VehicleState& state, uint64_t now) const;
    bool command(const DiagCommand& command, VehicleState& manual, uint64_t now);
    void ingest(const Frame& frame, VehicleState& manual, uint64_t now);
    bool next(uint64_t now, Frame& frame, Ecu& ecu);
    void submitted(Ecu ecu, const Frame& frame);
    void confirmed(Ecu ecu, const Frame& frame, bool sent, uint64_t now);
    void resetTransport();
    void updateLinks(uint64_t now);
    bool broadcastOnline(const Frame& frame) const;
    bool shapeEngine(Frame& frame, uint64_t& release, uint64_t now) const;
    const DiagnosticStatus& status() const { return status_; }
    const DiagnosticLog& log() const { return log_; }

private:
    std::array<IsoTp, 2> transports_;
    DiagnosticStatus status_{};
    DiagnosticLog log_{};
    uint16_t frozenRpm_ = 0;
    bool active(Fault fault) const;
    bool add(Ecu ecu, uint16_t code, uint8_t flags, const VehicleState& state);
    void clear(Ecu ecu, VehicleState& manual, uint64_t now);
    bool respond(Ecu ecu, bool functional, const DiagnosticPdu& request,
                 VehicleState& manual, uint64_t now, DiagnosticPdu& reply);
    void record(Ecu ecu, DiagEvent event, uint32_t id, const uint8_t* data, uint8_t length, uint64_t now);
};
}
