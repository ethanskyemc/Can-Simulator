// Circuit Canyon VehicleLab | Obd2.h | 0.1.0
// 0.2.0 - Share SAE PID encoders between live and frozen snapshots.
#pragma once
#include "../simulation/VehicleState.h"

namespace vl {
enum class PidSet : uint8_t { Current, Freeze, Transmission };
uint8_t encodeObdPid(uint8_t id, const VehicleState& state, uint8_t* bytes, PidSet set);
}
