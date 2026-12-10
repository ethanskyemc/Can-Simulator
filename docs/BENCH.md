# Phase 1 physical bench validation

Run these checks on a Waveshare ESP32-S3-CAN-2CH with a USB-C cable, two active Classic CAN peers (for example Kvaser Leaf v3 and CANable 2.1) and a separate diagnostic tester or OBD breakout. Record the board revision, firmware version, capture tool, bitrate, and test date. Use an isolated bench. Keep active synthetic traffic off operational vehicles.

## Power and wiring

1. Use USB-C or connect 7–36 V DC to the Waveshare power input with the marked polarity. Keep the 12 V OBD supply off the CAN terminals. A breakout and handheld scan tool may need a separate fused 12 V source.
2. With power off, connect CAN 1 H to the adapter's H and L to L. Wire CAN 2 to the other adapter. Keep the two H/L pairs separate. Where a reference is provided, use the isolated transceiver reference for the bus per the board and adapter documentation. The Waveshare CAN screw terminals expose H and L.
3. Terminate each differential bus with 120 Ω at each physical end. Use H3/R23 for CAN 1 and H4/R30 for CAN 2 where the board is an endpoint. Check for approximately 60 Ω between H and L on each unpowered, fully terminated bus. Confirm polarity against the silkscreen and [board pinout](HARDWARE.md).
4. On the GT100+ or other OBD bench breakout use pin 6 for CAN 1 H and pin 14 for CAN 1 L. Pin 4 is chassis ground, pin 5 is signal ground, and pin 16 is fused 12 V for the tool. Leave optional GM pin 1 disconnected. It requires a dedicated single-wire transceiver.

## Startup, channel isolation and persistence

1. Upload firmware and LittleFS per the [README](../README.md). Put both adapters in active CAN mode so they can ACK once transmission starts. Use 500 kbit/s on CAN 1 and 125 kbit/s on CAN 2. Start captures before resetting the Waveshare.
2. Join the AP and open the dashboard. Verify both channels report listen-only and both captures lack VehicleLab TX. On an already working bench with acknowledged traffic, verify ordinary frames appear as RX in the dashboard. For a two-node passive test use an external observer or a one-shot generator and verify the Waveshare does not provide an ACK while disarmed.
3. Click **Start simulation**. Compare each capture to the [DBC schedule](DBC.md). CAN 1 should see the powertrain IDs and CAN 2 should see the body IDs. Check that the 10 ms frames have stable intervals over a 60-second capture both with and without the dashboard connected. Record observed period, spread and drops.
4. Click **Stop all transmission** while capturing. Confirm both networks stop receiving synthetic broadcasts and Mode 01 probes get no reply. Confirm both channels return to listen-only. Restart traffic, power-cycle, and verify it boots disarmed again.
5. With simulation stopped, change CAN 2 to 250 kbit/s and save. Reset, confirm persisted status and capture on the new bitrate. With CAN 2 disabled and saved, repeat with CAN 1 still active. Restore defaults after testing. Record the smallest bitrate at which your setup sustains the full schedule. At low bitrates, the monitor may report busy opportunities because the fixed profile and external traffic compete for bus time.

## Signal consistency and scan tool

In metric display units enter 3000 RPM, 100 km/h, 90 °C coolant, 50% fuel, and 25% throttle. Confirm the dashboard values. Start simulation, decode the captured DBC frames and transmit the following queries on CAN 1. For each probe use `02 01 <PID> 00 00 00 00 00` on `7DF` and repeat on `7E0`.

| PID | Expected frame at 7E8 | Broadcast comparison |
| --- | --- | --- |
| 0C | `04 41 0C 2E E0 00 00 00` | 100, RPM 3000 |
| 0D | `03 41 0D 64 00 00 00 00` | 110, speed 100 km/h |
| 05 | `03 41 05 82 00 00 00 00` | 130, coolant 90 °C |
| 2F | `03 41 2F 80 00 00 00 00` | 131, fuel 50% before OBD quantization |
| 11 | `03 41 11 40 00 00 00 00` | 100, throttle 25% before OBD quantization |
| 00 | `06 41 00 98 18 80 01 00` | Supported PIDs 01–20 |
| 20 | `06 41 20 00 02 00 01 00` | Supported PIDs 21–40 |
| 40 | `06 41 40 40 80 00 10 00` | Supported PIDs 41–60 |

Try an unsupported PID and a probe on CAN 2. Verify silence. Connect the handheld scan tool to the breakout with the correct pin 16 supply and compare Mode 01 live data. Follow the [Phase 2 diagnostics procedures](DIAGNOSTICS.md) for VIN, DTCs, and fault injection.

## Error and load checks

- With traffic armed, remove the active ACK peer on each bus separately. Verify failures or error counters increase without wedging the dashboard or other bus. A missing ACK alone may produce an error-passive node without reaching bus-off.
- Reconnect an active peer. Verify traffic resumes. If your CAN test gear supports controlled error injection, induce bus-off in the isolated setup, remove the fault and confirm recovery. Repeat Stop during recovery and check both buses stay disarmed.
- Open two dashboard sessions. Disconnect and reconnect a client while the analyzer captures. Confirm timing and independent control remain intact. Stop from one client and confirm both show disarmed.
- Stress the monitor with external frames and confirm its drop counters may rise without blocking simulation. Check `/api/v1/system/status` for stable free heap and CAN stack headroom during an extended run.

## Verification boundary

Host tests verify the encoder against cantools, Mode 01 wire bytes, request filtering, schedule phases and missed-period behavior. The desktop and mobile dashboard were exercised against a mock device. The operator confirmed the Phase 1 firmware flashed and transmitted CAN alongside the dashboard. Physical timing, ACK behavior, bus-off recovery, power-cycle persistence and scan-tool interoperability are separate checks in the procedure above.
