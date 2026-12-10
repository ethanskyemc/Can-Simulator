# Development roadmap

- [x] Phase 1 source implementation. Waveshare dual Classical CAN, synthetic DBC, scheduler, manual controls, dashboard, AP, REST and WebSocket, OBD-II Mode 01, and bounded monitoring.
- [x] Phase 1 bring-up. The operator confirmed flashing, active CAN transmission and dashboard access.
- [ ] Complete the full Phase 1 bench checklist in BENCH.md.
- [x] Phase 2 source implementation. ISO-TP, VIN, additional OBD services, DTCs, freeze frames, readiness, fault injection and diagnostic logging.
- [ ] Phase 2 bench gate. Run the scan-tool and raw CAN checks in DIAGNOSTICS.md.
- [ ] Phase 3. Dynamic physics, full body and climate state, wake and sleep, vehicle visualization and per-ECU controls.
- [ ] Phase 4. Logging, playback, advanced monitor and transmitter, profile import, scenarios, reverse-engineering view and single-channel SLCAN.
- [ ] Phase 5. Verified Silverado and Porsche profiles, alternate controllers and dedicated physical layers.
- [ ] Phase 6. Evaluate dedicated hardware and CAN FD after simulator validation.

Phase 1 uses the protected standalone AP. Station setup and configurable network credentials are deferred. Only the generic profile is compiled in.
