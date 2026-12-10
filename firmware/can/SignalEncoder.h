// Circuit Canyon VehicleLab | SignalEncoder.h | 0.1.0
// Initial encoder interface for compact, generated DBC message descriptors.
#pragma once
#include "../hardware/ICanDriver.h"
#include "../simulation/VehicleState.h"
#include <cstddef>

namespace vl {
enum class SignalSource : uint8_t { State, Counter, Multiplexer, Checksum };
struct Signal {
    uint8_t start, length;
    bool littleEndian, isSigned;
    double factor, offset, minimum, maximum;
    int16_t muxValue;
    SignalSource source;
    double (*value)(const VehicleState&);
};

struct Message {
    const char* name;
    uint32_t id;
    uint8_t channel, dlc;
    bool extended;
    uint16_t periodMs, phaseMs;
    const Signal* signals;
    size_t signalCount;
};

Frame encode(const Message& message, const VehicleState& state, uint32_t sequence);
}
