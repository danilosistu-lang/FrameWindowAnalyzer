#include "sim/search.hpp"
#include "sim/tps.hpp"

#include <algorithm>
#include <cmath>

namespace sim {

// ---------------------------------------------------------------------------
// Search rate scaling
//
// Every tick-domain window in the search is authored in real time (milliseconds)
// or in native 240 Hz ticks. At a higher target TPS the same *real-time* window
// spans proportionally more steps, so the helpers below convert once and the
// search internals only ever see step counts.
// ---------------------------------------------------------------------------
double SearchOptions::tpsScale() const noexcept {
    return sim::tps::clampTps(targetTps) / sim::tps::kNativeTps;
}

uint32_t SearchOptions::minHoldTicks() const noexcept {
    const double ticks = std::max(0.0, minHoldMs) * sim::tps::clampTps(targetTps) / 1000.0;
    // Always allow at least one step: a 0 ms hold would make every action
    // impossible to represent.
    return static_cast<uint32_t>(std::max(1.0, std::round(ticks)));
}

uint32_t SearchOptions::commitWindowTicks() const noexcept {
    const double ticks = std::max(0.0, commitWindowMs) * sim::tps::clampTps(targetTps) / 1000.0;
    return static_cast<uint32_t>(std::max(1.0, std::round(ticks)));
}

double SearchOptions::scaledPressCost() const noexcept {
    // `pressCost` is authored relative to a 240 TPS search. At that rate the
    // effective cost is exactly what the caller asked for (0 by default, i.e.
    // pure progress scoring — stock solves are bit-identical to before this
    // module existed). Above 240 the cost grows linearly with the rate so the
    // *real-time* cost of a given plan is unchanged: a plan that toggles N
    // times per second pays N * pressCost either way, but at 6000 TPS it is
    // spread over 25x more steps, which is what stops the beam from spending
    // slots on 1/6000 s flutter.
    const double scale = std::max(1.0, tpsScale());
    return std::max(0.0, pressCost) * scale;
}

} // namespace sim
