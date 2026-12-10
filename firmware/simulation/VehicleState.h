// Circuit Canyon VehicleLab | VehicleState.h | 0.3.0
// Added typed powertrain, chassis, body, electrical and HVAC signals.
#pragma once
#include <cmath>
#include <bitset>
#include <cstddef>
#include <cstdint>

namespace vl {
enum class Ignition : uint8_t { Off, Accessory, Run, Start };
enum class Gear : uint8_t { Park, Reverse, Neutral, Drive, First, Second, Third, Fourth, Fifth, Sixth };
enum class LightSwitch : uint8_t { Off, Auto, Park, On };
enum class Range : uint8_t { Park, Reverse, Neutral, Drive, Low };
enum class Wiper : uint8_t { Off, Intermittent, Low, High };
enum class Vent : uint8_t { Face, Floor, Blend, Defrost };
enum class WindowMotion : uint8_t { Stopped, Opening, Closing };
enum class SimulationMode : uint8_t { Manual, Dynamic };

// Type, public field name, initial value, inclusive minimum, inclusive maximum.
#define VL_BASE_FIELDS(X) \
    X(Ignition, ignition, Ignition::Off, 0, 3) \
    X(Gear, gear, Gear::Park, 0, 9) \
    X(float, rpm, 0, 0, 12000) \
    X(float, speed_kmh, 0, 0, 255) \
    X(float, throttle_pct, 0, 0, 100) \
    X(float, accelerator_pct, 0, 0, 100) \
    X(float, engine_load_pct, 0, 0, 100) \
    X(float, coolant_c, 22, -40, 215) \
    X(float, oil_temp_c, 22, -40, 215) \
    X(float, oil_pressure_kpa, 0, 0, 1200) \
    X(float, fuel_pct, 70, 0, 100) \
    X(float, battery_v, 12.6f, 0, 24) \
    X(float, steering_deg, 0, -720, 720) \
    X(LightSwitch, light_switch, LightSwitch::Off, 0, 3) \
    X(bool, parking_lights, false, 0, 1) \
    X(bool, low_beam, false, 0, 1) \
    X(bool, high_beam, false, 0, 1) \
    X(bool, fog_lights, false, 0, 1) \
    X(bool, left_turn, false, 0, 1) \
    X(bool, right_turn, false, 0, 1) \
    X(bool, hazards, false, 0, 1) \
    X(bool, brake_lights, false, 0, 1) \
    X(bool, reverse_lights, false, 0, 1) \
    X(bool, parking_brake, false, 0, 1) \
    X(bool, driver_door, false, 0, 1) \
    X(bool, mil, false, 0, 1) \
    X(bool, abs_warning, false, 0, 1) \
    X(bool, traction_warning, false, 0, 1)


#define VL_ELECTRICAL_FIELDS(X) \
    X(bool, engine_running, false, 0, 1) \
    X(bool, cranking, false, 0, 1) \
    X(bool, key_present, false, 0, 1) \
    X(bool, charging, false, 0, 1) \
    X(bool, retained_accessory, false, 0, 1) \
    X(bool, vehicle_awake, true, 0, 1) \
    X(bool, powertrain_awake, true, 0, 1) \
    X(float, alternator_v, 0, 0, 24) \
    X(float, battery_soc_pct, 85, 0, 100)

#define VL_POWERTRAIN_FIELDS(X) \
    X(Range, transmission_range, Range::Park, 0, 4) \
    X(float, requested_torque_nm, 0, -600, 800) \
    X(float, actual_torque_nm, 0, -600, 800) \
    X(float, transmission_c, 22, -40, 215) \
    X(float, intake_c, 22, -40, 215) \
    X(float, ambient_c, 22, -40, 100) \
    X(float, maf_g_s, 0, 0, 650) \
    X(float, map_kpa, 100, 0, 255) \
    X(float, barometric_kpa, 100, 0, 255) \
    X(float, fuel_pressure_kpa, 0, 0, 765) \
    X(float, fuel_rate_lph, 0, 0, 200) \
    X(float, engine_runtime_s, 0, 0, 65535) \
    X(float, odometer_km, 0, 0, 999999) \
    X(float, trip_km, 0, 0, 9999) \
    X(float, ethanol_pct, 10, 0, 100) \
    X(float, stft_b1_pct, 0, -100, 99.21875) \
    X(float, ltft_b1_pct, 0, -100, 99.21875) \
    X(float, oxygen_b1s1_v, 0.45f, 0, 1.275) \
    X(float, oxygen_b1s2_v, 0.45f, 0, 1.275) \
    X(float, lambda, 1, 0, 2) \
    X(float, catalyst_b1s1_c, 22, -40, 1200) \
    X(float, catalyst_b1s2_c, 22, -40, 1200) \
    X(float, timing_deg, 0, -64, 63.5) \
    X(float, absolute_load_pct, 0, 0, 500) \
    X(float, distance_since_clear_km, 0, 0, 65535) \
    X(float, distance_with_mil_km, 0, 0, 65535)

#define VL_CHASSIS_FIELDS(X) \
    X(float, brake_pct, 0, 0, 100) \
    X(bool, brake_switch, false, 0, 1) \
    X(float, brake_pressure_bar, 0, 0, 200) \
    X(float, steering_rate_deg_s, 0, -1500, 1500) \
    X(float, wheel_fl_kmh, 0, 0, 300) \
    X(float, wheel_fr_kmh, 0, 0, 300) \
    X(float, wheel_rl_kmh, 0, 0, 300) \
    X(float, wheel_rr_kmh, 0, 0, 300) \
    X(float, longitudinal_m_s2, 0, -20, 20) \
    X(float, lateral_m_s2, 0, -20, 20) \
    X(float, yaw_deg_s, 0, -180, 180) \
    X(bool, abs_active, false, 0, 1) \
    X(bool, traction_active, false, 0, 1) \
    X(bool, stability_active, false, 0, 1) \
    X(float, tire_fl_kpa, 235, 0, 500) \
    X(float, tire_fr_kpa, 235, 0, 500) \
    X(float, tire_rl_kpa, 240, 0, 500) \
    X(float, tire_rr_kpa, 240, 0, 500)

#define VL_LIGHTING_FIELDS(X) \
    X(bool, auto_headlights, false, 0, 1) \
    X(bool, flash_to_pass, false, 0, 1) \
    X(bool, rear_fog, false, 0, 1) \
    X(bool, daytime_running, false, 0, 1) \
    X(bool, trailer_connected, false, 0, 1) \
    X(float, ambient_light_pct, 75, 0, 100) \
    X(bool, dome_lights, false, 0, 1) \
    X(bool, footwell_lights, false, 0, 1) \
    X(bool, dash_illumination, false, 0, 1) \
    X(float, instrument_dimmer_pct, 75, 0, 100) \
    X(float, ambient_brightness_pct, 0, 0, 100) \
    X(uint8_t, ambient_red, 160, 0, 255) \
    X(uint8_t, ambient_green, 110, 0, 255) \
    X(uint8_t, ambient_blue, 255, 0, 255)

#define VL_BODY_FIELDS(X) \
    X(bool, passenger_door, false, 0, 1) \
    X(bool, rear_left_door, false, 0, 1) \
    X(bool, rear_right_door, false, 0, 1) \
    X(bool, hood_open, false, 0, 1) \
    X(bool, trunk_open, false, 0, 1) \
    X(bool, central_locked, false, 0, 1) \
    X(bool, lock_fl, false, 0, 1) \
    X(bool, lock_fr, false, 0, 1) \
    X(bool, lock_rl, false, 0, 1) \
    X(bool, lock_rr, false, 0, 1) \
    X(float, window_fl_pct, 0, 0, 100) \
    X(float, window_fr_pct, 0, 0, 100) \
    X(float, window_rl_pct, 0, 0, 100) \
    X(float, window_rr_pct, 0, 0, 100) \
    X(WindowMotion, window_fl_motion, WindowMotion::Stopped, 0, 2) \
    X(WindowMotion, window_fr_motion, WindowMotion::Stopped, 0, 2) \
    X(WindowMotion, window_rl_motion, WindowMotion::Stopped, 0, 2) \
    X(WindowMotion, window_rr_motion, WindowMotion::Stopped, 0, 2) \
    X(Wiper, wipers, Wiper::Off, 0, 3) \
    X(bool, washer, false, 0, 1) \
    X(bool, horn, false, 0, 1) \
    X(bool, belt_fl, false, 0, 1) \
    X(bool, belt_fr, false, 0, 1) \
    X(bool, belt_rl, false, 0, 1) \
    X(bool, belt_rr, false, 0, 1) \
    X(bool, occupied_fl, false, 0, 1) \
    X(bool, occupied_fr, false, 0, 1) \
    X(bool, occupied_rl, false, 0, 1) \
    X(bool, occupied_rr, false, 0, 1) \
    X(float, mirror_left_x, 0, -100, 100) \
    X(float, mirror_left_y, 0, -100, 100) \
    X(float, mirror_right_x, 0, -100, 100) \
    X(float, mirror_right_y, 0, -100, 100)

#define VL_CLIMATE_FIELDS(X) \
    X(bool, hvac_power, false, 0, 1) \
    X(float, driver_set_c, 22, 16, 32) \
    X(float, passenger_set_c, 22, 16, 32) \
    X(float, cabin_c, 22, -40, 80) \
    X(uint8_t, blower, 0, 0, 7) \
    X(bool, ac_requested, false, 0, 1) \
    X(bool, ac_compressor, false, 0, 1) \
    X(bool, recirculate, false, 0, 1) \
    X(Vent, vent, Vent::Face, 0, 3) \
    X(bool, defrost, false, 0, 1) \
    X(bool, rear_defrost, false, 0, 1) \
    X(uint8_t, seat_heat_fl, 0, 0, 3) \
    X(uint8_t, seat_heat_fr, 0, 0, 3) \
    X(uint8_t, seat_vent_fl, 0, 0, 3) \
    X(uint8_t, seat_vent_fr, 0, 0, 3)

#define VL_VEHICLE_FIELDS(X) \
    VL_BASE_FIELDS(X) \
    VL_ELECTRICAL_FIELDS(X) \
    VL_POWERTRAIN_FIELDS(X) \
    VL_CHASSIS_FIELDS(X) \
    VL_LIGHTING_FIELDS(X) \
    VL_BODY_FIELDS(X) \
    VL_CLIMATE_FIELDS(X)

struct VehicleState {
#define VL_DECLARE(type, name, initial, minimum, maximum) type name = initial;
    VL_VEHICLE_FIELDS(VL_DECLARE)
#undef VL_DECLARE
};

enum class VehicleField : size_t {
#define VL_ENUM(type, name, initial, minimum, maximum) name,
    VL_VEHICLE_FIELDS(VL_ENUM)
#undef VL_ENUM
    Count
};

constexpr size_t fieldCount = static_cast<size_t>(VehicleField::Count);
using FieldMask = std::bitset<fieldCount>;

struct VehiclePatch {
    VehicleState values{};
    FieldMask fields{};
};
}
