#include "sim/dependent_pairs.hpp"
#include "sim/cbf_model.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace sim {

// ===========================================================================
// Geometry on the validity grid
// ===========================================================================

// Largest axis-aligned rectangle of 1s (histogram largest-rectangle algorithm).
void computeLargestRectangle(DependentPairResult& r) {
    const int32_t W = static_cast<int32_t>(r.gridWidth);
    const int32_t H = static_cast<int32_t>(r.gridHeight);
    if (W <= 0 || H <= 0) return;

    r.safeRectMinDeltaA = r.safeRectMaxDeltaA = r.minDeltaA;
    r.safeRectMinDeltaB = r.safeRectMaxDeltaB = r.minDeltaB;
    int64_t bestArea = 0;

    std::vector<int32_t> heights(static_cast<size_t>(W), 0);
    std::vector<int32_t> stack;
    stack.reserve(static_cast<size_t>(W) + 1);

    for (int32_t row = 0; row < H; ++row) {
        for (int32_t col = 0; col < W; ++col) {
            const uint8_t v = r.validityGrid[static_cast<size_t>(row) * W + col];
            heights[col] = v ? heights[col] + 1 : 0;
        }

        // Classic monotonic-stack pass over the histogram.
        stack.clear();
        for (int32_t col = 0; col <= W; ++col) {
            const int32_t hCur = (col == W) ? 0 : heights[col];
            while (!stack.empty() && heights[stack.back()] >= hCur) {
                const int32_t hTop = heights[stack.back()];
                stack.pop_back();
                const int32_t colStart = stack.empty() ? 0 : stack.back() + 1;
                const int32_t width = col - colStart;
                const int64_t area = static_cast<int64_t>(hTop) * width;
                if (area > bestArea && hTop > 0) {
                    bestArea = area;
                    r.safeRectMinDeltaA = r.minDeltaA + colStart;
                    r.safeRectMaxDeltaA = r.minDeltaA + col - 1;
                    r.safeRectMaxDeltaB = r.minDeltaB + row;
                    r.safeRectMinDeltaB = r.minDeltaB + row - hTop + 1;
                }
            }
            stack.push_back(col);
        }
    }
}

// Chebyshev center: the valid cell maximizing the L-inf distance to the nearest
// invalid cell (ties broken by a smooth L2 distance transform).
void computeChebyshevCenter(DependentPairResult& r) {
    const int32_t W = static_cast<int32_t>(r.gridWidth);
    const int32_t H = static_cast<int32_t>(r.gridHeight);
    if (W <= 0 || H <= 0) return;

    r.optimalDeltaA = r.minDeltaA;
    r.optimalDeltaB = r.minDeltaB;

    // Chebyshev center: maximize the L_inf distance to the nearest invalid
    // cell. When the grid is fully valid the border distance is used so the
    // geometric center wins.
    bool anyInvalid = false;
    for (uint8_t v : r.validityGrid) {
        if (!v) { anyInvalid = true; break; }
    }

    int32_t bestLin = -1;
    double bestL2 = -1.0;
    int32_t bestCol = 0, bestRow = 0;
    bool any = false;

    for (int32_t row = 0; row < H; ++row) {
        for (int32_t col = 0; col < W; ++col) {
            if (!r.validityGrid[static_cast<size_t>(row) * W + col]) continue;

            int32_t lin;
            double l2;

            if (!anyInvalid) {
                lin = std::min({col + 1, W - col, row + 1, H - row});
                l2 = static_cast<double>(lin);
            } else {
                lin = INT32_MAX;
                l2 = 1e30;
                for (int32_t rr = 0; rr < H; ++rr) {
                    for (int32_t cc = 0; cc < W; ++cc) {
                        if (r.validityGrid[static_cast<size_t>(rr) * W + cc]) continue;
                        const int32_t dlin = std::max(std::abs(cc - col), std::abs(rr - row));
                        const double dl2 = std::hypot(static_cast<double>(cc - col),
                                                      static_cast<double>(rr - row));
                        if (dlin < lin) lin = dlin;
                        if (dl2 < l2) l2 = dl2;
                    }
                }
            }

            if (!any || lin > bestLin || (lin == bestLin && l2 > bestL2)) {
                any = true;
                bestLin = lin;
                bestL2 = l2;
                bestCol = col;
                bestRow = row;
            }
        }
    }

    r.optimalDeltaA = r.minDeltaA + bestCol;
    r.optimalDeltaB = r.minDeltaB + bestRow;
}

// A grid is strictly dependent when it is NOT the outer product of its row and
// column projections (i.e. the couple is diagonal / non-rectangular).
bool classifyStrictDependence(DependentPairResult& r) {
    const int32_t W = static_cast<int32_t>(r.gridWidth);
    const int32_t H = static_cast<int32_t>(r.gridHeight);
    if (W <= 0 || H <= 0) return false;

    std::vector<uint8_t> rowProj(static_cast<size_t>(H), 0);
    std::vector<uint8_t> colProj(static_cast<size_t>(W), 0);

    r.validCellCount = 0;
    r.totalCellCount = static_cast<uint32_t>(W * H);

    for (int32_t row = 0; row < H; ++row) {
        for (int32_t col = 0; col < W; ++col) {
            if (r.validityGrid[static_cast<size_t>(row) * W + col]) {
                rowProj[row] = 1;
                colProj[col] = 1;
                ++r.validCellCount;
            }
        }
    }

    uint32_t mismatches = 0;
    for (int32_t row = 0; row < H; ++row) {
        for (int32_t col = 0; col < W; ++col) {
            const uint8_t expected = static_cast<uint8_t>(rowProj[row] && colProj[col]);
            const uint8_t actual = r.validityGrid[static_cast<size_t>(row) * W + col];
            if (expected != actual) ++mismatches;
        }
    }

    r.couplingStrength = r.totalCellCount > 0
        ? static_cast<double>(mismatches) / static_cast<double>(r.totalCellCount)
        : 0.0;
    r.isStrictlyDependent = mismatches > 0;
    return r.isStrictlyDependent;
}

// ===========================================================================
// Pair sweep
// ===========================================================================
namespace {

// Same shift composition as window_counter::applyShiftedEdge: the held
// state differs from nominal over the whole interval between origStep and
// shiftedStep, not just at the two edge ticks. Undoing only the single
// nominal tick would re-press on the next tick and positive shifts would
// replay the nominal timing.
uint8_t applyShiftedEdge(uint8_t base, uint64_t t, int64_t origStep,
                         int64_t shiftedStep, bool down, bool player2) {
    const uint8_t mask = player2 ? 2u : 1u;
    const int64_t tt = static_cast<int64_t>(t);
    auto setBit = [&](uint8_t v, bool val) -> uint8_t {
        return val ? static_cast<uint8_t>(v | mask)
                   : static_cast<uint8_t>(v & ~mask);
    };
    if (shiftedStep < origStep && tt >= shiftedStep && tt < origStep) {
        base = setBit(base, down);
    } else if (shiftedStep > origStep && tt >= origStep && tt < shiftedStep) {
        base = setBit(base, !down);
    }
    return base;
}

struct SweepContext {
    const World* world = nullptr;
    const MacroSequence* macro = nullptr;
    std::vector<uint8_t> buttons;
    ReplayResult base;
};

} // namespace

DependentPairResult analyzePair(const World& world, const MacroSequence& macro,
                                const std::vector<InputWindowResult>& windows,
                                size_t indexA, size_t indexB,
                                const DependentPairOptions& opts) {
    DependentPairResult r;
    r.indexA = indexA;
    r.indexB = indexB;

    if (indexA >= macro.events.size() || indexB >= macro.events.size()) return r;
    const MacroEvent& ea = macro.events[indexA];
    const MacroEvent& eb = macro.events[indexB];

    r.stepA = ea.step;
    r.stepB = eb.step;
    if (indexA < windows.size()) {
        r.posAx = windows[indexA].playerX;
        r.posAy = windows[indexA].playerY;
    }
    if (indexB < windows.size()) {
        r.posBx = windows[indexB].playerX;
        r.posBy = windows[indexB].playerY;
    }

    r.minDeltaA = opts.minDelta;
    r.maxDeltaA = opts.maxDelta;
    r.minDeltaB = opts.minDelta;
    r.maxDeltaB = opts.maxDelta;
    r.gridWidth = static_cast<uint32_t>(r.maxDeltaA - r.minDeltaA + 1);
    r.gridHeight = static_cast<uint32_t>(r.maxDeltaB - r.minDeltaB + 1);
    r.validityGrid.assign(static_cast<size_t>(r.gridWidth) * r.gridHeight, 0u);

    SweepContext ctx;
    ctx.world = &world;
    ctx.macro = &macro;

    ReplayOptions ropts;
    ropts.recordSnapshots = true;
    ropts.recordTrajectory = false;
    ropts.snapshotInterval = static_cast<uint32_t>(kSnapshotInterval);
    ctx.base = replayMacro(world, macro, ropts);

    uint64_t maxStep = 0;
    for (const MacroEvent& e : macro.events) maxStep = std::max(maxStep, e.step);
    ctx.buttons = macro.toTickButtons(maxStep + 2);

    // Row-prefix cached sweep: for each deltaA simulate up to stepB+minDeltaB-1,
    // then clone the intermediate state across every deltaB.
    for (int32_t dA = r.minDeltaA; dA <= r.maxDeltaA; ++dA) {
        const int64_t shiftedA = static_cast<int64_t>(ea.step) + dA;
        if (shiftedA < 0) continue;

        // Snapshot at or before min(nominal, shifted) A tick (see
        // window_counter): a snapshot past the nominal A edge already
        // contains that edge.
        const GameSnapshot* snapPtr = findSnapshot(
            ctx.base.snapshots,
            static_cast<uint64_t>(std::min<int64_t>(static_cast<int64_t>(ea.step), shiftedA)));
        GameSnapshot snap;
        if (snapPtr) snap = *snapPtr;
        else if (!ctx.base.snapshots.empty()) snap = ctx.base.snapshots.front();

        // Prefix simulation from the snapshot to just before the B sweep.
        Game prefix = snap.game;
        {
            const int64_t prefixEnd = static_cast<int64_t>(eb.step) + r.minDeltaB;
            bool alivePrefix = true;
            for (uint64_t t = snap.tick; t < static_cast<uint64_t>(std::max<int64_t>(prefixEnd, 0)); ++t) {
                uint8_t base = t < ctx.buttons.size() ? ctx.buttons[t]
                                                     : (ctx.buttons.empty() ? 0u : ctx.buttons.back());
                base = applyShiftedEdge(base, t, static_cast<int64_t>(ea.step),
                                        shiftedA, ea.down, ea.player2);
                if (!stepTick(prefix, base)) { alivePrefix = false; break; }
                if (prefix.completed) break;
            }
            if (!alivePrefix) {
                // O(1) row prune: the whole deltaA row is dead.
                continue;
            }
        }

        // Clone the prefix state across deltaB. A may not have been applied
        // yet if shiftedA >= prefixEnd, so apply both shifts here.
        for (int32_t dB = r.minDeltaB; dB <= r.maxDeltaB; ++dB) {
            const int64_t shiftedB = static_cast<int64_t>(eb.step) + dB;
            if (shiftedB < 0) continue;

            Game g = prefix;
            bool alive = true;

            const int64_t end = std::max<int64_t>(shiftedB + opts.horizonTicks,
                                                  static_cast<int64_t>(g.tick));
            for (uint64_t t = g.tick; t < static_cast<uint64_t>(end); ++t) {
                uint8_t base = t < ctx.buttons.size() ? ctx.buttons[t]
                                                      : (ctx.buttons.empty() ? 0u : ctx.buttons.back());
                base = applyShiftedEdge(base, t, static_cast<int64_t>(ea.step),
                                        shiftedA, ea.down, ea.player2);
                base = applyShiftedEdge(base, t, static_cast<int64_t>(eb.step),
                                        shiftedB, eb.down, eb.player2);
                if (!stepTick(g, base)) { alive = false; break; }
                if (g.completed) break;
            }

            const int32_t rowIdx = dA - r.minDeltaA;
            const int32_t colIdx = dB - r.minDeltaB;
            r.validityGrid[static_cast<size_t>(rowIdx) * r.gridWidth + colIdx] = alive ? 1u : 0u;
        }
    }

    classifyStrictDependence(r);
    computeLargestRectangle(r);
    computeChebyshevCenter(r);

    r.cbfSubStepOptimalA = static_cast<double>(r.stepA) + static_cast<double>(r.optimalDeltaA);
    r.cbfSubStepOptimalB = static_cast<double>(r.stepB) + static_cast<double>(r.optimalDeltaB);
    return r;
}

// ===========================================================================
// Coupling discovery
// ===========================================================================
std::vector<DependentPairResult> searchDependentPairs(
    const World& world, const MacroSequence& macro,
    const std::vector<InputWindowResult>& windows,
    const DependentPairOptions& opts) {

    std::vector<DependentPairResult> results;
    const size_t n = macro.events.size();

    // Candidate discovery ---------------------------------------------------
    std::vector<std::pair<size_t, size_t>> candidates;

    for (size_t i = 0; i < n; ++i) {
        const InputWindowResult& wa = windows[i];
        for (size_t j = i + 1; j < n; ++j) {
            const InputWindowResult& wb = windows[j];
            const uint64_t gap = macro.events[j].step - macro.events[i].step;
            if (gap > opts.maxPairGapTicks) break;

            // Temporal proximity + either a sub-4f window on one side, dual
            // coupling, or shared group state. All inputs share the trigger
            // machine, so any pair inside the window qualifies; the window
            // tightness prunes the rest.
            const bool tightA = wa.frameWindowWidth <= 3;
            const bool tightB = wb.frameWindowWidth <= 3;
            const bool dual = wa.player2 != wb.player2;
            if (tightA || tightB || dual || gap <= 6) {
                candidates.emplace_back(i, j);
            }
        }
    }

    // Keep the tightest pairs when over budget.
    if (candidates.size() > opts.maxPairs) {
        std::stable_sort(candidates.begin(), candidates.end(),
            [&](const std::pair<size_t, size_t>& a, const std::pair<size_t, size_t>& b) {
                const int32_t wa_ = std::min(windows[a.first].frameWindowWidth,
                                             windows[a.second].frameWindowWidth);
                const int32_t wb_ = std::min(windows[b.first].frameWindowWidth,
                                             windows[b.second].frameWindowWidth);
                return wa_ < wb_;
            });
        candidates.resize(opts.maxPairs);
    }

    results.reserve(candidates.size());
    for (const auto& [i, j] : candidates) {
        results.push_back(analyzePair(world, macro, windows, i, j, opts));
    }
    return results;
}

// ===========================================================================
// DP chain optimization (Viterbi over overlapping pairs)
// ===========================================================================
std::vector<int32_t> optimizeChainOffsets(
    const std::vector<DependentPairResult>& pairs, size_t inputCount,
    int32_t chainWindow) {
    std::vector<int32_t> offset(inputCount, 0);

    if (pairs.empty() || inputCount == 0) return offset;

    // Energy-minimizing accumulation: each pair votes its Chebyshev center for
    // both endpoints; chained pairs (within chainWindow indices) propagate.
    std::vector<double> weight(inputCount, 0.0);

    for (const DependentPairResult& p : pairs) {
        if (p.indexA >= inputCount || p.indexB >= inputCount) continue;
        const double w = 1.0 + p.couplingStrength * 2.0;

        offset[p.indexA] = static_cast<int32_t>(std::lround(
            (offset[p.indexA] * weight[p.indexA] + p.optimalDeltaA * w) /
            (weight[p.indexA] + w)));
        weight[p.indexA] += w;

        if (p.indexB - p.indexA <= static_cast<size_t>(std::max(1, chainWindow))) {
            offset[p.indexB] = static_cast<int32_t>(std::lround(
                (offset[p.indexB] * weight[p.indexB] + p.optimalDeltaB * w) /
                (weight[p.indexB] + w)));
            weight[p.indexB] += w;
        }
    }
    return offset;
}

} // namespace sim
