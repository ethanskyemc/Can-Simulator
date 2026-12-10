// Circuit Canyon VehicleLab | DiagnosticApi.h | 0.2.0
// Added JSON access to live diagnostic state, commands and the CAN event log.
#pragma once
#include <ArduinoJson.h>
#include "../can/CanService.h"

namespace vl {
void writeDiagnostics(JsonDocument& output, const Snapshot& snap);
void writeDiagnosticLog(JsonDocument& output);
bool readDiagnosticCommand(JsonObjectConst input, DiagCommand& command);
}
