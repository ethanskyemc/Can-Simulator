// Circuit Canyon VehicleLab | VehicleModel.h | 0.3.0
// Added bounded dynamic simulation, deterministic manual state and overrides.
#pragma once
#include "VehicleState.h"
#include "Modules.h"

namespace vl {
struct SimulationSettings {
    SimulationMode mode = SimulationMode::Manual;
    uint16_t sleepDelayS = 15;
    ModuleConfig modules{};
};

struct SimulationPatch {
    SimulationSettings values{};
    FieldMask clearOverrides{};
    Module module = Module::Count;
    bool setMode = false;
    bool setDelay = false;
    bool setEnabled = false;
    bool setRate = false;
    bool clearAll = false;
};

class VehicleModel {
public:
    void patch(const VehiclePatch& values);
    void configure(const SimulationPatch& patch);
    void step(uint64_t now, bool mil);
    void clearDiagnosticDistance();
    void clearManualMil();
    const VehicleState& manual() const { return manual_; }
    const VehicleState& state() const { return state_; }
    const SimulationSettings& settings() const { return settings_; }
    const FieldMask& overrides() const { return override_; }
    bool awake(Module module) const;
    static bool automatic(VehicleField field);

private:
    void power(uint64_t now);
    void powertrain(float dt, bool mil);
    void chassis(float dt);
    void comfort(float dt, uint64_t now);
    void seedDynamic();
    void applyOverrides();
    VehicleState manual_{};
    VehicleState state_{};
    VehicleState next_{};
    SimulationSettings settings_{};
    FieldMask override_{};
    uint64_t lastUs_ = 0, quietSince_ = 0, rapSince_ = 0, crankSince_ = 0;
    Ignition lastIgnition_ = Ignition::Off;
    double odometerPrecise_ = 0;
    float priorSteering_ = 0;
};
}
