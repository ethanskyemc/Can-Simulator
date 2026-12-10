// Circuit Canyon VehicleLab | SignalEncoder.cpp | 0.1.0
// Initial DBC bit packing, scaling, multiplexing, rolling counter and checksum.
#include "SignalEncoder.h"
#include <algorithm>

namespace vl {
namespace {
void putBits(Frame& frame, const Signal& signal, int64_t raw) {
    const uint64_t bits = static_cast<uint64_t>(raw);
    unsigned bit = signal.start;
    for (unsigned i = 0; i < signal.length; ++i) {
        const unsigned shift = signal.littleEndian ? i : signal.length - 1 - i;
        if ((bits >> shift) & 1U) frame.data[bit / 8] |= 1U << (bit % 8);
        bit = signal.littleEndian ? bit + 1 : (bit % 8 == 0 ? bit + 15 : bit - 1);
    }
}
}

Frame encode(const Message& message, const VehicleState& state, uint32_t sequence) {
    Frame frame{};
    frame.id = message.id;
    frame.extended = message.extended;
    frame.channel = message.channel;
    frame.dlc = message.dlc;
    frame.transmit = true;
    const auto page = sequence % 2;
    const Signal* checksum = nullptr;
    for (size_t i = 0; i < message.signalCount; ++i) {
        const auto& signal = message.signals[i];
        if (signal.muxValue >= 0 && static_cast<unsigned>(signal.muxValue) != page) continue;
        double value = 0;
        switch (signal.source) {
            case SignalSource::State: value = signal.value(state); break;
            case SignalSource::Counter: value = sequence & 0x0f; break;
            case SignalSource::Multiplexer: value = page; break;
            case SignalSource::Checksum: checksum = &signal; continue;
        }
        const double bounded = std::clamp(value, signal.minimum, signal.maximum);
        const auto raw = std::llround((bounded - signal.offset) / signal.factor);
        putBits(frame, signal, raw);
    }
    if (checksum) {
        uint8_t sum = static_cast<uint8_t>(frame.id) + static_cast<uint8_t>(frame.id >> 8);
        for (uint8_t byte : frame.data) sum += byte;
        putBits(frame, *checksum, sum);
    }
    return frame;
}
}
