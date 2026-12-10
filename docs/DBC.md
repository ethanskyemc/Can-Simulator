# Generic ICE profile 1.0.0

Both networks use stable synthetic assignments. The [canonical DBC](../profiles/generic_ice/vehicle.dbc) describes frame and signal encoding. The [manifest](../profiles/generic_ice/manifest.json) supplies channel numbers, schedule phase and diagnostic addresses. Load the DBC into SavvyCAN or another DBC-capable capture tool and use the channel column below to identify the source bus.

| Channel | ID (hex) | Message | Logical source | Interval |
| --- | --- | --- | --- | --- |
| CAN 1 | 100 | EngineFast | ECM | 10 ms |
| CAN 1 | 110 | ChassisSpeed | ABS | 20 ms |
| CAN 1 | 111 | SteeringAngle | SAS | 10 ms |
| CAN 1 | 120 | Transmission | TCM | 50 ms |
| CAN 1 | 130 | EngineSensors | ECM | 200 ms |
| CAN 1 | 131 | FuelLevel | ECM | 1000 ms |
| CAN 2 | 200 | BodyLights | BCM | 100 ms |
| CAN 2 | 201 | BodyAccess | BCM | 100 ms |
| CAN 2 | 18FF42F0 (extended) | Electrical | BMS | 250 ms |

All transmit frames have eight data bytes. EngineFast packs RPM as little-endian quarter-RPM and throttle as half-percent. Its four-bit counter occupies bits 48–51 and advances for every frame submitted to the controller. Its checksum is the low eight bits of the sum of both ID bytes and payload bytes 0–6. Skipped or failed sends can cause gaps in observed counters. The Electrical frame alternates page 0 for battery voltage and page 1 for ignition. Road speed and steering angle use Motorola ordering. Steering angle is signed.

## Regeneration and testing

```sh
python3 -m venv .venv
.venv/bin/pip install -r tools/requirements.txt
.venv/bin/python tools/dbc_compiler.py
PYTHON=.venv/bin/python tests/run.sh
```

The compiler uses cantools strict validation to catch overlapping or invalid bit layouts. It checks duplicate IDs by channel and format, schedule metadata and representable scaling. It generates firmware descriptors, cantools-encoded reference vectors and the downloadable DBC. Update the profile version whenever a published ID, schedule or encoding changes.
