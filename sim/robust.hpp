#pragma once

// Post-search timing window centering (robustifyPlan).

#include <cstdint>
#include <vector>

#include "sim/macro_ir.hpp"
#include "sim/window_counter.hpp"

namespace sim {

struct RobustifyOptions {
    int32_t maxShiftTicks = 6;
    double  minWidthTicks = 1.0;   // inputs narrower than this get re-centred
    bool    centerCbf = true;
    uint32_t subdivisions = 64;
};

// Shifts every press/release of `macro` toward the center of its measured
// survival window, keeping the macro valid (verified with the counter).
MacroSequence robustifyPlan(const World& world, const MacroSequence& macro,
                            const RobustifyOptions& opts = {});

} // namespace sim
