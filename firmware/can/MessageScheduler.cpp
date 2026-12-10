// Circuit Canyon VehicleLab | MessageScheduler.cpp | 0.1.0
// Initial schedule epoch and per-message phase offsets.
#include "MessageScheduler.h"

namespace vl {
void MessageScheduler::start(uint64_t nowUs) {
    for (size_t i = 0; i < count; ++i) {
        slots_[i] = {nowUs + generic::messages[i].phaseMs * 1000ULL, 0};
    }
}
}
