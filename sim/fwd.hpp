#pragma once

#include <cstdint>
#include <vector>
#include <cstddef>

namespace sim {

// Lightweight projection of DependentPairResult for reports, avoiding a
// circular include between window_counter.hpp and dependent_pairs.hpp.
struct DependentPairInfo {
    size_t   indexA = 0;
    size_t   indexB = 0;
    uint64_t stepA = 0;
    uint64_t stepB = 0;
    uint32_t gridWidth = 0;
    uint32_t gridHeight = 0;
    uint32_t validCellCount = 0;
    uint32_t totalCellCount = 0;
    bool     isStrictlyDependent = false;
    double   couplingStrength = 0.0;
    int32_t  optimalDeltaA = 0;
    int32_t  optimalDeltaB = 0;

    // Optional sub-step pair refinement (Ultra Sub-FP preset).
    bool     subStepRefined = false;
    double   subStepDeltaA = 0.0;   // fractional tick offset for input A
    double   subStepDeltaB = 0.0;   // fractional tick offset for input B

    double posAx = 0.0, posAy = 0.0;
    double posBx = 0.0, posBy = 0.0;

    // Compact validity grid (0/1) for heatmaps, row-major.
    std::vector<uint8_t> validityGrid;
};

} // namespace sim
