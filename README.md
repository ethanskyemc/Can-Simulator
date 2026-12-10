# Circuit Canyon VehicleLab

VehicleLab runs a synthetic gasoline vehicle on the Waveshare ESP32-S3-CAN-2CH. A local instrument cluster controls the same manual state used by powertrain CAN, body CAN and OBD-II.

## Build and open the dashboard

1. Install PlatformIO Core in a supported Python environment. The pinned target uses ESP32 Arduino 2.0.17 and PlatformIO Espressif32 6.13.0.
2. Run `pio run -e waveshare-can-2ch` and `pio run -e waveshare-can-2ch -t buildfs`.
3. With the Waveshare board connected to USB, run the same commands with `-t upload` and `-t uploadfs` respectively. Add `--upload-port <port>` when multiple boards are present. Uploading the filesystem image replaces saved settings.
4. Open the USB serial monitor with `pio device monitor -b 115200`. Press reset if needed to read the device-generated Wi-Fi password. Join the displayed `VehicleLab-XXXX` network and open [192.168.4.1](http://192.168.4.1/) or [vehiclelab.local](http://vehiclelab.local/) on a host with mDNS.
5. Wire an isolated bench using the [bench procedure](docs/BENCH.md). Use **Start simulation** only when ready to send traffic. **Stop all transmission** cancels queued sends and returns both enabled channels to monitoring. An on-wire frame can finish.

The firmware can serve its API before web assets are uploaded. CAN channel settings and diagnostic VIN and padding are saved explicitly to LittleFS. The access point password persists on that filesystem. Simulation state, diagnostic memory and the transmit arm are volatile.

## Architecture

- `firmware/hardware` adapts the Waveshare native TWAI and SPI XL2515 to a common Classical CAN interface.
- `firmware/simulation` defines the vehicle's independent manual controls. The CAN service owns both controllers and schedules from snapshots using a monotonic clock.
- `firmware/can` packs versioned synthetic signals and records bounded monitor samples. `firmware/diagnostics` runs the ECM and TCM diagnostic endpoints on CAN 1, including ISO-TP and fault injection.
- `firmware/web` serves the REST API, WebSocket and files in `data`. HTTP work runs below the CAN task's priority.
- `profiles/generic_ice` holds the canonical DBC and metadata. `tools` builds the firmware tables and cantools test vectors.

See [API](docs/API.md), [DBC](docs/DBC.md), [hardware](docs/HARDWARE.md), [roadmap](docs/ROADMAP.md), and [changelog](CHANGELOG.md).

## Cluster and diagnostics

The five-gauge cluster shows oil temperature, road speed, engine speed, coolant
and fuel, and oil pressure. The tachometer shows the selected gear. Telltales
follow the simulated vehicle state.

Use **Diagnostics** to select the ECM or TCM, add trouble codes, inspect freeze
frames, set readiness, apply faults and view recent CAN diagnostic traffic.
Stop transmission before applying VIN and ISO-TP padding changes. Mode 04
clears stored and pending codes while preserving permanent codes for the
current bench session. See [Diagnostics](docs/DIAGNOSTICS.md) for protocol
coverage and bench procedures.

## Software verification

Install the dependencies in [tools/requirements.txt](tools/requirements.txt)
and run the host suite. It checks the DBC vectors, scheduler, PID encoding,
ISO-TP transport and OBD services.

```sh
PYTHON=.venv/bin/python tests/run.sh
```

The browser check uses Node.js and a Chromium installation. It runs on localhost
against a mock device and does not access a CAN interface.

```sh
npm install --prefix tests --no-package-lock playwright-core@1.65.2 ws@8.23.2
VEHICLELAB_CHROME=/path/to/chrome node tests/browser.cjs
```
