# VehicleLab development

- Treat VehicleLab as an isolated bench simulator. Boot with transmission disarmed. Require a fresh explicit start after every reboot, keep Stop All Transmission available, use single-shot controller transmission and never bridge the two ports automatically.
- Verify board pins, controller, oscillator, transceiver and power against vendor references before adding a board. Advertise only supported physical layers and rates.
- Keep one typed vehicle state in metric units. UI, DBC encoding and diagnostics consume snapshots of that state. Manual values remain independent.
- Keep CAN ownership and monotonic scheduling separate from web and persistence. Bound queues, monitor batches and request sizes. Surface errors and avoid blocking time-critical work.
- Version firmware and profiles. Keep stable, documented synthetic IDs. Identify the source and confidence of OEM mappings.
- Use C++ with the pinned ESP32 Arduino toolchain, local LittleFS assets and versioned REST and WebSocket contracts. Document setup, bench wiring, API, limitations and profile changes.
- Add file, project, version, purpose and change notes to new firmware source files. Run host tests and build firmware and filesystem before marking a phase complete. Report physical validation only when performed.
