#pragma once

// Dependent Pair Search Engine.
//
// Detects coupled click pairs (i, j), runs a pruned 2D joint offset sweep over
// (deltaA, deltaB), and performs geometric analysis of the resulting 2D
// validity matrix: strict-dependence classification, maximum inscribed
// independent rectangle, Chebyshev optimal center, and DP chain optimization.

#include <cstdint>
#include <vector>

#include "sim/window_counter.hpp"

namespace sim {

struct DependentPairResult {
    size_t   indexA = 0;
    size_t   indexB = 0;
    uint64_t stepA = 0;
    uint64_t stepB = 0;
    double   posAx = 0.0, posAy = 0.0;
    double   posBx = 0.0, posBy = 0.0;

    int32_t  minDeltaA = 0, maxDeltaA = 0;
    int32_t  minDeltaB = 0, maxDeltaB = 0;
    uint32_t gridWidth = 0;   // maxDeltaA - minDeltaA + 1
    uint32_t gridHeight = 0;  // maxDeltaB - minDeltaB + 1
    std::vector<uint8_t> validityGrid; // row-major [gridHeight * gridWidth], 1=valid

    uint32_t validCellCount = 0;
    uint32_t totalCellCount = 0;
    bool     isStrictlyDependent = false; // non-rectangular / diagonal coupling
    double   couplingStrength = 0.0;      // [0.0, 1.0] deviation from independence

    // Largest axis-aligned rectangle of 1s inside validityGrid
    int32_t  safeRectMinDeltaA = 0, safeRectMaxDeltaA = 0;
    int32_t  safeRectMinDeltaB = 0, safeRectMaxDeltaB = 0;

    // Chebyshev center (maximizes L_inf / L2 distance to nearest invalid cell)
    int32_t  optimalDeltaA = 0;
    int32_t  optimalDeltaB = 0;
    double   cbfSubStepOptimalA = 0.0;
    double   cbfSubStepOptimalB = 0.0;
};

struct DependentPairOptions {
    int32_t  minDelta = -12;
    int32_t  maxDelta = 12;
    int32_t  horizonTicks = 90;
    uint32_t maxPairGapTicks = 180;
    size_t   maxPairs = 128;
    int32_t  chainWindow = 8;   // DP chain overlap distance in input indices
};

// Steps 1-3 of the engine for one pair: sweeps the (deltaA, deltaB) grid and
// fills every geometric field of the result.
DependentPairResult analyzePair(const World& world, const MacroSequence& macro,
                                const std::vector<InputWindowResult>& windows,
                                size_t indexA, size_t indexB,
                                const DependentPairOptions& opts);

// Full discovery + analysis pass.
std::vector<DependentPairResult> searchDependentPairs(
    const World& world, const MacroSequence& macro,
    const std::vector<InputWindowResult>& windows,
    const DependentPairOptions& opts);

// Viterbi / DP chain optimization over overlapping pairs: returns, for every
// input index that participates in a chain, the delta that centers it.
std::vector<int32_t> optimizeChainOffsets(
    const std::vector<DependentPairResult>& pairs, size_t inputCount,
    int32_t chainWindow);

// Geometric helpers (exposed for self-tests).
void computeLargestRectangle(DependentPairResult& r);
void computeChebyshevCenter(DependentPairResult& r);
bool classifyStrictDependence(DependentPairResult& r);

} // namespace sim
