// Circuit Canyon VehicleLab | MessageScheduler.h | 0.1.0
// Initial monotonic scheduler with per-message intervals and no catch-up bursts.
#pragma once
#include "GenericProfile.h"

namespace vl {
class MessageScheduler {
public:
    void start(uint64_t nowUs);
    template<typename Submit>
    void run(uint64_t nowUs, const VehicleState& state, Submit submit) {
        for (size_t i = 0; i < count; ++i) {
            auto& slot = slots_[i];
            const auto& message = generic::messages[i];
            if (nowUs < slot.dueUs) continue;
            const uint64_t period = message.periodMs * 1000ULL;
            const uint64_t skipped = (nowUs - slot.dueUs) / period;
            slot.dueUs += (skipped + 1) * period;
            missed_[message.channel - 1] += skipped;
            if (submit(encode(message, state, slot.sequence))) ++slot.sequence;
        }
    }
    uint32_t missed(unsigned channelIndex) const { return missed_[channelIndex]; }

private:
    static constexpr size_t count = sizeof(generic::messages) / sizeof(Message);
    struct Slot { uint64_t dueUs; uint32_t sequence; };
    Slot slots_[count]{};
    uint32_t missed_[2]{};
};
}
