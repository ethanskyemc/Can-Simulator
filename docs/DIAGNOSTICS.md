# Phase 2 diagnostics

The generic ICE profile exposes two virtual ECUs on CAN 1. The default synthetic
VIN is `VLABENCH9S0000001`. The dashboard and diagnostics share the CAN task's
effective vehicle state. Manual controls retain their requested values while a
fault overrides a sensor. DTCs, readiness, freeze frames, ECU link state and
fault settings reset at reboot. VIN and padding persist when saved from the
dashboard.

| ECU | Physical request | Response | Coverage |
| --- | --- | --- | --- |
| ECM | `7E0` | `7E8` | Modes 01, 02, 03, 04, 06, 07, 09 and 0A |
| TCM | `7E1` | `7E9` | Physical 01 (speed, voltage and their bitmaps), physical 02 (same plus freeze trigger) and 03, 04, 07, 0A |

Functional requests use `7DF`. The ECM answers supported services. The TCM
also answers functional 03, 04, 07 and 0A. Continue a multi-frame response on
the corresponding **physical** request ID using Flow Control. The transport
uses 11-bit normal addressing on Classical CAN, one conversation per endpoint,
64-byte payload buffers, one-second transport timeouts, and optional transmit
padding. STmin is honored at the CAN task's approximately 1 ms service
resolution. UDS, 29-bit addresses, CAN FD and OEM profiles are outside this
phase.

## DTCs and readiness

Each ECU holds up to 16 unique codes with independent stored, pending and
permanent flags. The first stored code captures freeze frame 0. Mode 04 clears
stored and pending flags and the freeze frame in the addressed ECU. The ECM
also resets modeled readiness and the manual MIL switch. Mode 0A continues
reporting permanent flags until the operator removes the simulated code or
reboots. Mode 06 exposes a synthetic catalyst-bank-1 count test when that
monitor has run. A catalyst fault records a failing result. Clearing the ECM
resets readiness and test results. Drive-cycle aging is outside this phase.

## Fault presets

| Index | Preset | Effect |
| --- | --- | --- |
| 0 | P0300 | Stored misfire DTC with periodic RPM and load dips |
| 1 | P0118 | Stored coolant DTC and effective coolant temperature of −40 °C |
| 2 | P0128 | Stored warmup DTC and coolant capped at 65 °C |
| 3 | P0562 | Stored voltage DTC and effective battery voltage capped at 10.5 V |
| 4 | P0171 | Stored lean DTC and MIL |
| 5 | P0420 | Stored catalyst DTC, MIL and failed Mode 06 catalyst test |
| 6 | U0100 | ECM dropout with communication DTC stored in the TCM |
| 7 | U0101 | TCM dropout with communication DTC stored in the ECM |
| 8 | Missing engine message | Suppresses broadcast `100` |
| 9 | Delayed engine message | Adds at least 4 ms to broadcast `100` |
| 10 | Frozen broadcast RPM | Holds the `100` RPM field at its activation value |
| 11 | Invalid application checksum | Inverts the encoded `100` checksum byte |
| 12 | Incorrect rolling counter | Toggles bit 3 of the `100` application counter |
| 13 | Engine message jitter | Alternates added delay on `100` |

Communication faults alter selected broadcasts or availability. Frame faults
use valid physical CAN frames. Offline ECUs stop both diagnostic replies and
their assigned broadcasts. The intermittent mode cycles online and offline at
500 ms intervals. Disabling a preset restores its state effect while its logged
DTC remains. Mode 04 clears codes without disabling active fault presets.
Re-enable a cleared preset to inject the code again.

## Bench verification

Use an isolated Waveshare bench and follow [BENCH.md](BENCH.md) for setup.
The bytes below are expected results for a physical capture.

1. Arm the device and send `02 09 02 00 00 00 00 00` on `7DF` or `7E0`. Expect
   `10 14 49 02 01 56 4C 41` at `7E8`. Send
   `30 01 05 00 00 00 00 00` at `7E0`. Expect one segment starting `21`.
   Send a second physical Flow Control frame. Verify `22` completes the
   17-character VIN and the consecutive frames respect the requested gap.
2. Set 3,000 RPM and add stored P0300. Set 4,500 RPM. Send
   `03 02 0C 00 00 00 00 00` at `7E0`. Expect
   `05 42 0C 00 2E E0 00 00` for frozen RPM. Verify that PID 0C in Mode 01
   reports the new value.
3. Add pending P0118 and permanent P0420. Query modes 03, 07 and 0A using an
   ISO-TP single frame with a one-byte query. Send Mode 04 and verify the
   `44` acknowledgment, Mode 03 and 07 counts of zero, empty freeze frame,
   and the permanent P0420 retained by 0A.
4. Mark catalyst readiness complete, query `02 06 21` at `7E0` and complete
   Flow Control. Compare the passing result with the result after enabling
   P0420. Clear and verify the readiness and results reset.
5. Send `02 01 0D` at `7E1` and verify a speed reply at `7E9`. Set TCM
   communication to offline. Verify its reply and broadcast `120` stop
   while the ECM remains online.
6. Activate a coolant or voltage fault. Compare the gauge, DBC decode and
   live Mode 01 response. Disable the fault and verify recovery. Inject an
   application checksum fault and inspect the altered byte in the capture.
7. Stop transmission during a VIN exchange. Verify the device ceases sending
   segments and stays disarmed until explicitly restarted. Check the request
   and any transmitted segments in the dashboard's diagnostic log.
8. With transmission disarmed, change the VIN and pad byte. Save, reboot and
   verify both persisted. Repeat a Mode 01 request to confirm the pad byte.
   Confirm the device boots disarmed.

Protocol references: [Linux ISO-TP documentation](https://docs.kernel.org/networking/iso15765-2.html)
and [SAE J1979 service layouts](https://s3-us-west-1.amazonaws.com/ptab-filings%2FIPR2023-00504%2F1075).
