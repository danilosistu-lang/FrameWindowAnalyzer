#include "sim/macro_parsers.hpp"

#include <algorithm>

namespace sim {

std::vector<uint8_t> MacroSequence::toTickButtons(uint64_t minTicks) const {
    uint64_t lastStep = minTicks;
    for (const MacroEvent& e : events) lastStep = std::max(lastStep, e.step);
    std::vector<uint8_t> ticks(static_cast<size_t>(lastStep + 2), 0u);
    if (events.empty()) return ticks;

    // Events are sorted by (step, subStep, player2, down) after sanitization.
    // Apply every event whose step is <= t so missed ticks keep their state.
    size_t evIdx = 0;
    bool p1 = false, p2 = false;
    for (size_t t = 0; t < ticks.size(); ++t) {
        while (evIdx < events.size() && events[evIdx].step <= t) {
            const MacroEvent& e = events[evIdx++];
            if (e.player2) p2 = e.down; else p1 = e.down;
            // If two events for the same tick exist, the later one wins.
        }
        uint8_t bits = 0;
        if (p1) bits |= 1u;
        if (p2) bits |= 2u;
        ticks[t] = bits;
    }
    return ticks;
}

} // namespace sim
