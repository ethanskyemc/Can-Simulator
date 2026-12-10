// Circuit Canyon VehicleLab | CanService.h | 0.1.0
// Initial CAN task interface, shared snapshots and bounded monitoring queue.
#pragma once
#include "MessageScheduler.h"
#include "../diagnostics/Diagnostics.h"
#include "../storage/Settings.h"

namespace vl {
enum class Action : uint8_t { Start, Stop, Configure, Vehicle, Diagnostic };
enum class Result : uint8_t { Ok, Busy, Hardware, Timeout, Disabled, Invalid };

struct ChannelMetrics {
    BusStatus driver{};
    uint32_t sent = 0;
    uint32_t received = 0;
    uint32_t failed = 0;
    uint32_t busy = 0;
    uint32_t deadlinesMissed = 0;
    uint32_t busOffEvents = 0;
};

struct Snapshot {
    VehicleState vehicle{};
    VehicleState manual{};
    Settings settings{};
    ChannelMetrics channels[2]{};
    bool armed = false;
    uint32_t monitorDropped = 0;
    uint32_t stackMinimum = 0;
};

bool startCanTask(const Settings& settings);
Snapshot snapshot();
Result setVehicle(const VehicleState& state);
Result controlDiagnostics(const DiagCommand& command);
DiagnosticStatus diagnosticStatus();
DiagnosticLog diagnosticLog();
Result controlCan(Action action, const Settings& settings = {});
bool takeMonitorFrame(Frame& frame);
}
