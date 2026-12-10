// Circuit Canyon VehicleLab | Modules.h | 0.3.0
// Added virtual ECU identities, power domains and independent schedule controls.
#pragma once
#include <array>
#include <cstdint>
#include <cstddef>

namespace vl {
enum class Module : uint8_t { ECM, TCM, ABS, SAS, BCM, IPC, BMS, HVAC, GWM, TPMS, Count };
struct ModuleInfo {
    const char* id;
    const char* name;
    uint8_t channel;
    bool powertrain;
};
inline constexpr ModuleInfo modules[] = {
    {"ECM", "Engine", 1, true}, {"TCM", "Transmission", 1, true},
    {"ABS", "Brakes", 1, true}, {"SAS", "Steering angle", 1, true},
    {"BCM", "Body", 2, false}, {"IPC", "Instrument cluster", 2, false},
    {"BMS", "Battery", 2, false}, {"HVAC", "Climate", 2, false},
    {"GWM", "Gateway", 2, false}, {"TPMS", "Tire pressure", 2, false}
};
inline constexpr size_t moduleIndex(Module module) { return static_cast<size_t>(module); }
static_assert(sizeof(modules) / sizeof(ModuleInfo) == moduleIndex(Module::Count));

struct ModuleSettings {
    bool enabled = true;
    uint8_t periodMultiplier = 1;
};
using ModuleConfig = std::array<ModuleSettings, moduleIndex(Module::Count)>;
}
