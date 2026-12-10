# VehicleLab API v1

Use `http://192.168.4.1` or `http://vehiclelab.local` from the device's protected access point. All clients admitted to that network share control authority. Write requests accept the local hostnames and same-origin browser requests. Clients such as curl may omit Origin. All times use the firmware's monotonic clock.

## REST

| Method and path | Request and response |
| --- | --- |
| `GET /api/v1/state` | Full effective vehicle state |
| `POST /api/v1/state` | Nonempty partial state object. Applies all fields together to the manual inputs and returns the effective state |
| `GET /api/v1/config` | Settings schema version, two channel objects and supported bitrates |
| `POST /api/v1/config` | Object with a two-entry `channels` array. Disarm first. Applies and saves settings to LittleFS |
| `GET /api/v1/can/status` | Transmit arm, channel mode, controller name, bitrate and counters |
| `POST /api/v1/can/start` | Empty JSON object. Arms configured channels and starts the periodic schedule |
| `POST /api/v1/can/stop` | Empty JSON object. Disarms broadcasts and diagnostics and cancels pending TX |
| `GET /api/v1/diagnostics` | Diagnostic setup, ECU state, codes, freeze frames, readiness, faults and Mode 01 PID bytes |
| `GET /api/v1/diagnostics/log` | Up to 24 diagnostic events, newest first |
| `POST /api/v1/diagnostics` | Diagnostic commands described below |
| `GET /api/v1/profiles` | Built-in profile ID, version, confidence and DBC download path |
| `GET /api/v1/system/status` | Firmware version, uptime, current free heap and minimum CAN-task stack headroom |
| `GET /generic_ice.dbc` | Downloadable DBC for both networks |

Send POST bodies with `Content-Type: application/json`. The limit is 768 bytes. Errors return JSON with an `error` string. A config storage failure returns HTTP 507 and reports that settings took effect only for the current boot. Invalid patches leave the current state intact.

Set the five bench comparison values:

```sh
curl -sS http://192.168.4.1/api/v1/state \
  -H 'Content-Type: application/json' \
  -d '{"rpm":3000,"speed_kmh":100,"coolant_c":90,"fuel_pct":50,"throttle_pct":25}'
```

Save two independent channel settings:

```json
{"channels":[{"bitrate":500000,"enabled":true},{"bitrate":125000,"enabled":true}]}
```

## Vehicle state

| Key | Meaning and valid range |
| --- | --- |
| `ignition` | Integers 0 Off, 1 ACC, 2 Run, 3 Start |
| `gear` | Integers 0 Park, 1 Reverse, 2 Neutral, 3 Drive, 4–9 first through sixth |
| `rpm` | 0–12000 rpm |
| `speed_kmh` | 0–255 km/h |
| `throttle_pct`, `accelerator_pct`, `engine_load_pct`, `fuel_pct` | 0–100 percent |
| `coolant_c`, `oil_temp_c` | −40–215 °C |
| `oil_pressure_kpa` | 0–1200 kPa |
| `battery_v` | 0–24 V |
| `steering_deg` | −720–720 degrees |
| `light_switch` | Integers 0 Off, 1 Auto, 2 Park, 3 On |
| `parking_lights`, `low_beam`, `high_beam`, `fog_lights` | Boolean |
| `left_turn`, `right_turn`, `hazards`, `brake_lights`, `reverse_lights` | Boolean |
| `parking_brake`, `driver_door`, `mil`, `abs_warning`, `traction_warning` | Boolean |

In manual mode, ignition, gear, light switch and individual outputs are independently editable. The display can convert units. REST, DBC and diagnostics use metric engineering units.

## WebSocket

Connect to `ws://192.168.4.1/api/v1/ws` or the equivalent mDNS address. Valid text commands are:

```json
{"type":"state.patch","id":1,"state":{"rpm":3000}}
{"type":"can.start","id":2}
{"type":"can.stop","id":3}
```

Each command receives an `ack` with its numeric `id` when provided. Successful state changes return effective `state` and base `manual`. Start and stop acknowledgements contain `can`. Errors provide an `error` string.

The device sends `update` messages approximately every 100 ms with `state`, `manual`, `can` and `frames`. `state` contains effective values after active sensor faults. `manual` contains the operator's input values. Frames are arrays of `[timestamp_us, channel, id, flags, dlc, hex_payload]`. Flag bits 0, 1 and 2 respectively mark TX, extended ID and RTR. TX monitor entries are controller-confirmed sends. Monitor timestamps are software observation times. A 128-frame queue and 32-frame batches bound monitor work. Use an external capture tool for lossless timing analysis.

Channel states are `off`, `listen`, `active`, `bus-off`, `recovering` and `fault`. Error counters are controller TEC/REC snapshots. `tx_busy` counts schedule opportunities skipped because a send was in flight. `deadlines_missed` counts elapsed periods skipped by the scheduler. `rx_overflows` counts controller receive loss indications. `monitor_dropped` counts samples rejected by the software monitor queue.

## Mode 01

CAN 1 accepts standard Classical CAN at functional `0x7DF`, physical ECM
`0x7E0` and physical TCM `0x7E1`. The ECM responds at `0x7E8` and the TCM at
`0x7E9`. Send one PID per Mode 01 request. For wire formats and services, see
[Diagnostics](DIAGNOSTICS.md).

| PID | Value |
| --- | --- |
| `00`, `20`, `40` | Supported PID bitmaps |
| `01` | MIL, stored DTC count and spark-ignition readiness (ECM) |
| `04`, `05` | Calculated engine load and coolant temperature |
| `0C`, `0D` | Engine RPM and road speed |
| `11`, `2F` | Absolute throttle and fuel level |
| `42`, `49`, `5C` | Control module voltage, accelerator position D and engine oil temperature |

## Diagnostic commands

POST one command object to `/api/v1/diagnostics`. Commands return the updated
diagnostic snapshot. Trouble-code flags are a bitmask with stored = 1,
pending = 2 and permanent = 4. Readiness masks use the same bit positions as
Mode 01 PID 01. VIN and padding changes require disarmed transmission and
are saved to LittleFS.

The event log returns arrays of
`[time_us, ecu, event, can_id, byte_array]`. A zero CAN ID indicates a locally
generated event. RX bytes show the first eight service bytes of a decoded
request. TX bytes show the confirmed CAN frame data.

```json
{"action":"add","ecu":"ECM","code":"P0300","flags":5}
{"action":"remove","ecu":"ECM","code":"P0300"}
{"action":"clear","ecu":"ECM"}
{"action":"readiness","continuous":7,"other":33}
{"action":"link","ecu":"TCM","mode":"intermittent"}
{"action":"fault","index":1,"enabled":true}
{"action":"options","vin":"VLABENCH9S0000001","padded":true,"pad_byte":0}
```
