// Circuit Canyon VehicleLab | VehicleModel.cpp | 0.3.0
// Added simplified drivetrain, electrical, chassis, lighting and climate behaviors.
#include "VehicleModel.h"
#include <algorithm>
#include <cmath>

namespace vl {
namespace {
constexpr size_t index(VehicleField field) { return static_cast<size_t>(field); }

#define VL_AUTO_FIELDS(X) \
    X(engine_running) X(cranking) X(charging) X(retained_accessory) X(vehicle_awake) X(powertrain_awake) \
    X(alternator_v) X(battery_soc_pct) X(battery_v) X(gear) X(rpm) X(speed_kmh) X(throttle_pct) X(engine_load_pct) \
    X(requested_torque_nm) X(actual_torque_nm) X(transmission_c) X(coolant_c) X(oil_temp_c) X(oil_pressure_kpa) \
    X(intake_c) X(maf_g_s) X(map_kpa) X(fuel_pressure_kpa) X(fuel_rate_lph) X(fuel_pct) X(engine_runtime_s) \
    X(odometer_km) X(trip_km) X(oxygen_b1s1_v) X(oxygen_b1s2_v) X(lambda) \
    X(catalyst_b1s1_c) X(catalyst_b1s2_c) X(timing_deg) X(absolute_load_pct) \
    X(distance_since_clear_km) X(distance_with_mil_km) X(brake_switch) X(brake_pressure_bar) \
    X(steering_rate_deg_s) X(wheel_fl_kmh) X(wheel_fr_kmh) X(wheel_rl_kmh) X(wheel_rr_kmh) \
    X(longitudinal_m_s2) X(lateral_m_s2) X(yaw_deg_s) X(abs_active) X(traction_active) X(stability_active) \
    X(auto_headlights) X(parking_lights) X(low_beam) X(daytime_running) X(brake_lights) X(reverse_lights) \
    X(dome_lights) X(footwell_lights) X(dash_illumination) X(lock_fl) X(lock_fr) X(lock_rl) X(lock_rr) \
    X(window_fl_pct) X(window_fr_pct) X(window_rl_pct) X(window_rr_pct) X(cabin_c) X(ac_compressor)

float approach(float value, float target, float rate, float dt) {
    return value + (target - value) * std::min(1.0f, rate * dt);
}

bool accessOpen(const VehicleState& state) {
    return state.driver_door || state.passenger_door || state.rear_left_door ||
           state.rear_right_door || state.hood_open || state.trunk_open;
}

void moveWindow(float& position, WindowMotion motion, float dt) {
    if (motion == WindowMotion::Stopped) return;
    const float rate = motion == WindowMotion::Opening ? 32.0f : -32.0f;
    position = std::clamp(position + rate * dt, 0.0f, 100.0f);
}
}

bool VehicleModel::automatic(VehicleField field) {
    switch (field) {
#define VL_AUTO_CASE(name) case VehicleField::name: return true;
        VL_AUTO_FIELDS(VL_AUTO_CASE)
#undef VL_AUTO_CASE
        default: return false;
    }
}

void VehicleModel::patch(const VehiclePatch& patch) {
    if (patch.fields.test(index(VehicleField::odometer_km))) odometerPrecise_ = patch.values.odometer_km;
#define VL_PATCH(type, name, initial, minimum, maximum) \
    if (patch.fields.test(index(VehicleField::name))) { \
        manual_.name = patch.values.name; \
        if (settings_.mode == SimulationMode::Dynamic && automatic(VehicleField::name)) { \
            override_.set(index(VehicleField::name)); \
            next_.name = manual_.name; \
        } \
    }
    VL_VEHICLE_FIELDS(VL_PATCH)
#undef VL_PATCH
}

void VehicleModel::seedDynamic() {
    next_ = manual_;
    odometerPrecise_ = manual_.odometer_km;
    lastUs_ = quietSince_ = rapSince_ = crankSince_ = 0;
    lastIgnition_ = manual_.ignition;
    priorSteering_ = manual_.steering_deg;
}

void VehicleModel::configure(const SimulationPatch& patch) {
    if (patch.setDelay) settings_.sleepDelayS = patch.values.sleepDelayS;
    if (patch.setMode && settings_.mode != patch.values.mode) {
        if (patch.values.mode == SimulationMode::Dynamic) seedDynamic();
        else manual_ = state_;
        settings_.mode = patch.values.mode;
        override_.reset();
    }
    if (patch.clearAll) override_.reset();
    else override_ &= ~patch.clearOverrides;
    if (patch.module != Module::Count) {
        const auto idx = moduleIndex(patch.module);
        if (patch.setEnabled) settings_.modules[idx].enabled = patch.values.modules[idx].enabled;
        if (patch.setRate) settings_.modules[idx].periodMultiplier = patch.values.modules[idx].periodMultiplier;
    }
}

void VehicleModel::power(uint64_t now) {
    auto& s = next_;
    const bool on = s.ignition == Ignition::Run || s.ignition == Ignition::Start;
    const bool accessory = s.ignition == Ignition::Accessory;
    if (s.ignition == Ignition::Start && !crankSince_) crankSince_ = now + 1;
    if (s.ignition != Ignition::Start) crankSince_ = 0;
    s.cranking = crankSince_ && now + 1 - crankSince_ < 650000 && !s.engine_running && s.key_present;
    const bool canStart = s.key_present && s.fuel_pct > 0 && s.battery_soc_pct > 5 &&
                          (s.transmission_range == Range::Park || s.transmission_range == Range::Neutral);
    const bool crankFinished = crankSince_ && now + 1 - crankSince_ >= 650000;
    s.engine_running = on && s.key_present && (s.engine_running || (canStart && crankFinished)) && s.fuel_pct > 0;
    if (!on && !accessory && lastIgnition_ != Ignition::Off) rapSince_ = now + 1;
    if (on || accessory || accessOpen(s) || s.central_locked) rapSince_ = 0;
    s.retained_accessory = rapSince_ && now + 1 - rapSince_ < 30000000;
    const bool wake = on || accessory || s.key_present || s.retained_accessory || !s.central_locked || accessOpen(s);
    if (wake) quietSince_ = 0;
    else if (!quietSince_) quietSince_ = now + 1;
    s.vehicle_awake = wake || now + 1 - quietSince_ < settings_.sleepDelayS * 1000000ULL;
    s.powertrain_awake = on || s.cranking || s.engine_running;
    s.charging = s.engine_running;
    s.alternator_v = s.charging ? 14.25f : 0.0f;
    s.battery_v = s.charging ? s.alternator_v : (11.6f + s.battery_soc_pct * 0.013f - (s.cranking ? 2.1f : 0.0f));
    lastIgnition_ = s.ignition;
}

void VehicleModel::powertrain(float dt, bool mil) {
    auto& s = next_;
    const float pedal = s.accelerator_pct / 100.0f;
    const float brake = s.brake_pct / 100.0f;
    const bool forward = s.transmission_range == Range::Drive || s.transmission_range == Range::Low;
    const bool reverse = s.transmission_range == Range::Reverse;
    const bool engaged = forward || reverse;
    s.throttle_pct = approach(s.throttle_pct, s.engine_running ? 5 + pedal * 95 : 0, 8, dt);
    s.requested_torque_nm = s.engine_running ? pedal * 360 : 0;
    s.actual_torque_nm = approach(s.actual_torque_nm, s.requested_torque_nm, 6, dt);
    const float speedMps = s.speed_kmh / 3.6f;
    const float tractive = s.engine_running && engaged ? 0.28f + std::max(0.0f, s.actual_torque_nm) / 118.0f : 0;
    const float retardation = (speedMps > 0 ? 0.17f + speedMps * speedMps * 0.0009f : 0) +
                              brake * 8.5f + (s.parking_brake ? 5.0f : 0);
    float targetSpeed = std::clamp(s.speed_kmh + (tractive - retardation) * dt * 3.6f, 0.0f, reverse ? 40.0f : 255.0f);
    // Selecting reverse at speed applies braking without a discontinuous speed change.
    if (reverse && s.speed_kmh > 40) targetSpeed = std::max(40.0f, s.speed_kmh - dt * 14.0f);
    if (s.transmission_range == Range::Park) targetSpeed = std::max(0.0f, s.speed_kmh - dt * 25.0f);
    s.longitudinal_m_s2 = dt > 0 ? (targetSpeed - s.speed_kmh) / (dt * 3.6f) : 0;
    s.speed_kmh = targetSpeed;

    unsigned drivingGear = s.gear >= Gear::First ? static_cast<unsigned>(s.gear) - 3 : 1;
    const float shiftSpeeds[] = {0, 20, 38, 61, 91, 128};
    const unsigned maxGear = s.transmission_range == Range::Low ? 2 : 6;
    drivingGear = std::min(drivingGear, maxGear);
    if (drivingGear < maxGear && s.speed_kmh > shiftSpeeds[drivingGear] * (1 + 0.65f * pedal)) ++drivingGear;
    else if (drivingGear > 1 && s.speed_kmh < shiftSpeeds[drivingGear - 1] * (0.80f + 0.40f * pedal)) --drivingGear;
    s.gear = forward ? static_cast<Gear>(drivingGear + 3) : static_cast<Gear>(s.transmission_range);
    const float ratios[] = {3.9f, 2.6f, 1.8f, 1.3f, 1.0f, 0.79f};
    const float coupledRpm = s.speed_kmh * 25.5f * ratios[reverse ? 0 : drivingGear - 1];
    const float runningRpm = engaged ? std::max(740.0f + pedal * 800, coupledRpm + pedal * 400)
                                     : 740.0f + pedal * 5500;
    s.rpm = approach(s.rpm, s.engine_running ? std::min(runningRpm, 6800.0f) : s.cranking ? 260.0f : 0.0f, 8, dt);
    s.engine_load_pct = s.engine_running ? std::min(100.0f, 13 + pedal * 82 + s.rpm / 1400) : 0;
    s.absolute_load_pct = s.engine_load_pct;
    s.intake_c = approach(s.intake_c, s.ambient_c + (s.engine_running ? 14.0f : 0), 0.08f, dt);
    s.coolant_c = approach(s.coolant_c, s.engine_running ? 89 + pedal * 13 : s.ambient_c, 0.022f, dt);
    s.oil_temp_c = approach(s.oil_temp_c, s.engine_running ? 93 + pedal * 25 : s.ambient_c, 0.012f, dt);
    s.transmission_c = approach(s.transmission_c, s.engine_running ? 70 + pedal * 26 : s.ambient_c, 0.009f, dt);
    s.oil_pressure_kpa = s.engine_running ? std::clamp(90 + s.rpm * 0.067f - (s.oil_temp_c - 70) * 0.75f, 0.0f, 650.0f) : 0;
    s.maf_g_s = s.engine_running ? (s.rpm / 1000) * (3.8f + pedal * 12) : 0;
    s.map_kpa = std::clamp(s.engine_running ? s.barometric_kpa * (0.27f + pedal * 0.73f) : s.barometric_kpa, 0.0f, 255.0f);
    s.fuel_pressure_kpa = s.powertrain_awake ? 390 + pedal * 55 : 0;
    s.fuel_rate_lph = s.engine_running ? 0.8f + s.maf_g_s * 0.27f : 0;
    s.fuel_pct = std::max(0.0f, s.fuel_pct - s.fuel_rate_lph * dt * 100 / (3600 * 62));
    s.engine_runtime_s = s.engine_running ? std::min(65535.0f, s.engine_runtime_s + dt) : 0;
    s.battery_soc_pct = std::clamp(s.battery_soc_pct + dt * (s.charging ? 0.012f : s.cranking ? -0.12f : -0.0006f), 0.0f, 100.0f);
    const float distance = s.speed_kmh * dt / 3600;
    s.trip_km = std::min(9999.0f, s.trip_km + distance);
    s.odometer_km = std::min(999999.0f, static_cast<float>(odometerPrecise_ += distance));
    s.distance_since_clear_km = std::min(65535.0f, s.distance_since_clear_km + distance);
    if (mil) s.distance_with_mil_km = std::min(65535.0f, s.distance_with_mil_km + distance);
    s.lambda = s.engine_running ? 1.0f - pedal * 0.13f : 1.0f;
    s.oxygen_b1s1_v = s.engine_running ? 0.45f + pedal * 0.35f : 0.45f;
    s.oxygen_b1s2_v = approach(s.oxygen_b1s2_v, s.oxygen_b1s1_v - 0.03f, 0.5f, dt);
    s.catalyst_b1s1_c = approach(s.catalyst_b1s1_c, s.engine_running ? 420 + pedal * 320 : s.ambient_c, 0.018f, dt);
    s.catalyst_b1s2_c = approach(s.catalyst_b1s2_c, s.catalyst_b1s1_c - (s.engine_running ? 35 : 0), 0.013f, dt);
    s.timing_deg = s.engine_running ? 10 + s.rpm / 450 - pedal * 8 : 0;
}

void VehicleModel::chassis(float dt) {
    auto& s = next_;
    const float speedMps = s.speed_kmh / 3.6f;
    const float curvature = std::tan(s.steering_deg / 16.0f * 0.0174533f) / 2.7f;
    const float lateral = speedMps * speedMps * curvature;
    s.steering_rate_deg_s = dt > 0 ? (s.steering_deg - priorSteering_) / dt : 0;
    priorSteering_ = s.steering_deg;
    s.yaw_deg_s = speedMps * curvature * 57.29578f;
    s.lateral_m_s2 = lateral;
    s.brake_switch = s.brake_pct > 2;
    s.brake_pressure_bar = s.brake_pct * 1.45f;
    s.abs_active = s.brake_pct > 84 && s.speed_kmh > 11;
    s.traction_active = s.accelerator_pct > 90 && s.speed_kmh < 20 && s.engine_running;
    s.stability_active = std::abs(lateral) > 6.2f;
    const float wheelDelta = s.speed_kmh * curvature * 0.78f;
    const float slip = s.abs_active ? 0.94f : 1.0f;
    s.wheel_fl_kmh = (s.speed_kmh - wheelDelta) * slip;
    s.wheel_fr_kmh = (s.speed_kmh + wheelDelta) * slip;
    s.wheel_rl_kmh = s.speed_kmh - wheelDelta;
    s.wheel_rr_kmh = s.speed_kmh + wheelDelta;
}

void VehicleModel::comfort(float dt, uint64_t now) {
    auto& s = next_;
    s.auto_headlights = s.light_switch == LightSwitch::Auto && (s.ambient_light_pct < 24 ||
                       (s.auto_headlights && s.ambient_light_pct < 34));
    s.parking_lights = s.light_switch == LightSwitch::On || s.light_switch == LightSwitch::Park || s.auto_headlights;
    s.low_beam = s.light_switch == LightSwitch::On || s.auto_headlights;
    s.daytime_running = s.engine_running && !s.low_beam;
    s.high_beam = manual_.high_beam || s.flash_to_pass;
    const bool pulse = now % 800000 < 400000;
    s.left_turn = pulse && (manual_.left_turn || s.hazards);
    s.right_turn = pulse && (manual_.right_turn || s.hazards);
    s.brake_lights = s.brake_switch;
    s.reverse_lights = s.powertrain_awake && s.transmission_range == Range::Reverse;
    s.dome_lights = s.vehicle_awake && accessOpen(s);
    s.footwell_lights = s.dome_lights;
    s.dash_illumination = s.parking_lights && s.instrument_dimmer_pct > 0;
    s.lock_fl = s.lock_fr = s.lock_rl = s.lock_rr = s.central_locked;
    const bool accessories = s.ignition != Ignition::Off || s.retained_accessory;
    if (accessories) {
        moveWindow(s.window_fl_pct, s.window_fl_motion, dt);
        moveWindow(s.window_fr_pct, s.window_fr_motion, dt);
        moveWindow(s.window_rl_pct, s.window_rl_motion, dt);
        moveWindow(s.window_rr_pct, s.window_rr_motion, dt);
    }
    s.ac_compressor = s.hvac_power && accessories && s.engine_running && (s.ac_requested || s.defrost);
    const float mix = s.blower / 7.0f;
    float target = s.ambient_c;
    if (s.hvac_power && accessories && s.blower) {
        const float setpoint = (s.driver_set_c + s.passenger_set_c) * 0.5f;
        const float heat = s.ambient_c + std::max(0.0f, s.coolant_c - s.ambient_c) * 0.5f;
        target = std::clamp(setpoint, s.ac_compressor ? s.ambient_c - 24 : s.ambient_c, heat);
    }
    const float gain = accessOpen(s) ? 0.14f : 0.02f + 0.13f * mix * (s.recirculate ? 1.25f : 1);
    s.cabin_c = approach(s.cabin_c, accessOpen(s) ? s.ambient_c : target, gain, dt);
}

void VehicleModel::step(uint64_t now, bool mil) {
    if (settings_.mode == SimulationMode::Manual) {
        state_ = manual_;
        return;
    }
    const float dt = lastUs_ ? std::min<uint64_t>(now - lastUs_, 100000) * 0.000001f : 0;
    lastUs_ = now;
#define VL_INPUT(type, name, initial, minimum, maximum) \
    if (!automatic(VehicleField::name) || override_.test(index(VehicleField::name))) next_.name = manual_.name;
    VL_VEHICLE_FIELDS(VL_INPUT)
#undef VL_INPUT

    // Reapply overrides between stages to preserve the requested published values.
    power(now);
    applyOverrides();
    powertrain(dt, mil);
    applyOverrides();
    chassis(dt);
    applyOverrides();
    comfort(dt, now);
    applyOverrides();
#define VL_CLAMP(type, name, initial, minimum, maximum) \
    next_.name = static_cast<type>(std::clamp(static_cast<double>(next_.name), static_cast<double>(minimum), static_cast<double>(maximum)));
    VL_VEHICLE_FIELDS(VL_CLAMP)
#undef VL_CLAMP
    state_ = next_;
}

void VehicleModel::applyOverrides() {
    if (override_.none()) return;
#define VL_OVERRIDE(name) if (override_.test(index(VehicleField::name))) next_.name = manual_.name;
    VL_AUTO_FIELDS(VL_OVERRIDE)
#undef VL_OVERRIDE
}

void VehicleModel::clearDiagnosticDistance() {
    manual_.distance_since_clear_km = manual_.distance_with_mil_km = 0;
    next_.distance_since_clear_km = next_.distance_with_mil_km = 0;
    state_.distance_since_clear_km = state_.distance_with_mil_km = 0;
}

void VehicleModel::clearManualMil() { manual_.mil = next_.mil = state_.mil = false; }

bool VehicleModel::awake(Module module) const {
    const auto idx = moduleIndex(module);
    return settings_.modules[idx].enabled && (modules[idx].powertrain ? state_.powertrain_awake : state_.vehicle_awake);
}
}
