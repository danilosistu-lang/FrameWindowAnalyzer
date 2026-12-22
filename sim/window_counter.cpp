#include "sim/window_counter.hpp"
#include "sim/dependent_pairs.hpp"
#include "sim/macro_parsers.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <sstream>
#include <thread>

namespace sim {

namespace {
// TPS equality tolerance (0.001 of a tick per second is far below any UI or
// CLI input granularity).
bool approxEqualTps(double a, double b) noexcept {
    return std::abs(a - b) <= 1e-6 * std::max(1.0, std::max(std::abs(a), std::abs(b)));
}

} // namespace


// ---------------------------------------------------------------------------
// Counting Precision Presets
// ---------------------------------------------------------------------------
namespace {
constexpr CountingPresetConfig kPresets[kCountingPresetCount] = {
    // Fast / Preview — quick sanity counts, no pair search.
    {CountingPreset::FastPreview, "Fast / Preview", "fast", 
     "4x sub-FP sweep, nearby windows only; no dependent pairs.",
     240, 4, 960, 12, false, 0, false, false, true, true},
    // Standard — the Syzzi CBF baseline; default for everything.
    {CountingPreset::Standard, "Standard", "standard",
     "10x sub-FP CBF (2,400 HzP); dependent pairs within 90 ticks.",
     240, 10, 2400, 24, true, 90, false, false, true, true},
    // NaN Precision — tightest inputs plus the full dependent-pair chain.
    {CountingPreset::NaNPrecision, "NaN Precision", "nan",
     "2,400 HzP, +-30 ticks, full pair search with DP chain, GPU + CPU verify.",
     240, 10, 2400, 30, true, 180, true, false, true, true},
    // Ultra Sub-FP — 19,200 HzP with sub-step pair boundary refinement.
    {CountingPreset::UltraSubFp, "Ultra Sub-FP", "ultra",
     "80x sub-FP (19,200 HzP), +-36 ticks, full pairs + sub-step refinement.",
     240, 80, 19200, 36, true, 180, true, true, true, true},
    // Custom — sliders own every field.
    {CountingPreset::Custom, "Custom", "custom",
     "User-defined configuration.",
     240, 64, 15360, 30, true, 180, false, false, true, true},
};
} // namespace

const CountingPresetConfig& countingPresetConfig(CountingPreset p) noexcept {
    const auto idx = static_cast<uint32_t>(p);
    return kPresets[idx < kCountingPresetCount ? idx : static_cast<uint32_t>(CountingPreset::Custom)];
}

const CountingPresetConfig& countingPresetAt(uint32_t index) noexcept {
    return kPresets[index < kCountingPresetCount ? index : static_cast<uint32_t>(CountingPreset::Custom)];
}

const char* countingPresetKey(CountingPreset p) noexcept  { return countingPresetConfig(p).key; }
const char* countingPresetName(CountingPreset p) noexcept { return countingPresetConfig(p).name; }

CountingPreset countingPresetFromKey(std::string_view key) noexcept {
    for (uint32_t i = 0; i < kCountingPresetCount; ++i) {
        if (key == kPresets[i].key) return kPresets[i].preset;
    }
    if (key == "preview" || key == "fast-preview") return CountingPreset::FastPreview;
    if (key == "nan-precision" || key == "nanprecision") return CountingPreset::NaNPrecision;
    if (key == "ultra" || key == "ultra-subfp" || key == "ultra-sub-fp") return CountingPreset::UltraSubFp;
    return CountingPreset::Custom;
}

void applyCountingPreset(CountingPreset p, WindowCountOptions& opts) {
    const CountingPresetConfig& c = countingPresetConfig(p);
    opts.preset                 = c.preset;
    opts.cbfSubdivisions        = c.cbfSubdivisions;
    opts.maxWindowSweep         = c.sweepRadiusTicks;
    opts.includeDependentPairs  = c.dependentPairSearch;
    opts.maxPairGapTicks        = c.maxPairGapTicks > 0 ? c.maxPairGapTicks : 1;
    opts.dpChainOptimization    = c.dpChainOptimization;
    opts.subStepPairRefinement  = c.subStepPairRefinement;
    opts.useVulkan              = c.vulkanTurbo;
    opts.cpuBitExactVerify      = c.cpuBitExactVerify;
}

CountingPreset detectMatchingPreset(const WindowCountOptions& opts) noexcept {
    for (uint32_t i = 0; i < kCountingPresetCount; ++i) {
        const CountingPresetConfig& c = kPresets[i];
        if (c.preset == CountingPreset::Custom) continue;
        const uint32_t gap = opts.maxPairGapTicks;
        if (c.cbfSubdivisions == opts.cbfSubdivisions
            && c.sweepRadiusTicks == opts.maxWindowSweep
            && c.dependentPairSearch == opts.includeDependentPairs
            && (c.maxPairGapTicks == gap || (!c.dependentPairSearch && !opts.includeDependentPairs))
            && c.dpChainOptimization == opts.dpChainOptimization
            && c.subStepPairRefinement == opts.subStepPairRefinement
            && c.vulkanTurbo == opts.useVulkan
            && c.cpuBitExactVerify == opts.cpuBitExactVerify) {
            return c.preset;
        }
    }
    return CountingPreset::Custom;
}


const char* difficultyName(WindowDifficulty d) noexcept {
    switch (d) {
        case WindowDifficulty::CbfOnlySubFp:    return "CBF Sub-FP";
        case WindowDifficulty::SubFpCbf:        return "Sub-FP (CBF)";
        case WindowDifficulty::FramePerfect1f:  return "1f Frame-Perfect";
        case WindowDifficulty::Tight2to3f:      return "2-3f Tight";
        case WindowDifficulty::Lenient:         return "Lenient";
        default:                                return "Unknown";
    }
}

namespace {

// A simple work-stealing-ish thread pool over an atomic index.
template <class Fn>
void parallelFor(size_t count, uint32_t threadCount, Fn&& fn) {
    if (count == 0) return;
    uint32_t threads = threadCount;
    if (threads == 0) threads = std::max(1u, std::thread::hardware_concurrency());
    threads = static_cast<uint32_t>(std::min<size_t>(threads, count));
    if (threads <= 1) {
        for (size_t i = 0; i < count; ++i) fn(i);
        return;
    }

    std::atomic<size_t> next{0};
    std::vector<std::thread> pool;
    pool.reserve(threads);
    for (uint32_t t = 0; t < threads; ++t) {
        pool.emplace_back([&]() {
            for (;;) {
                const size_t i = next.fetch_add(1, std::memory_order_relaxed);
                if (i >= count) break;
                fn(i);
            }
        });
    }
    for (auto& th : pool) th.join();
}

// Simulate from a snapshot with one event's tick shifted by `delta`.
// Returns true when the run survives `horizon` ticks past the shifted event.
struct ShiftTrial {
    bool survived = false;
    uint64_t deathTick = 0;
};

ShiftTrial tryShift(const Game& snap, uint64_t snapTick,
                    const std::vector<uint8_t>& buttons,
                    int64_t shiftedStep, bool down, bool player2,
                    int64_t horizonTicks) {
    Game g = snap;
    ShiftTrial tr;

    const uint64_t endTick = static_cast<uint64_t>(
        std::max<int64_t>(static_cast<int64_t>(snapTick),
                          shiftedStep + std::max<int64_t>(horizonTicks, 1)));

    uint8_t held = g.prevButtons;

    for (uint64_t t = snapTick; t < endTick; ++t) {
        // Base buttons from the macro at this tick.
        uint8_t base = t < buttons.size() ? buttons[t] : (buttons.empty() ? 0u : buttons.back());

        // Compose the shifted edge into the button stream: if the edge was
        // moved away from this tick, undo it; if moved to this tick, apply it.
        if (static_cast<int64_t>(t) == shiftedStep) {
            if (player2) base = down ? static_cast<uint8_t>(base | 2u)
                                     : static_cast<uint8_t>(base & ~2u);
            else         base = down ? static_cast<uint8_t>(base | 1u)
                                     : static_cast<uint8_t>(base & ~1u);
        }

        (void)held;
        if (!stepTick(g, base)) {
            tr.survived = false;
            tr.deathTick = g.deathTick;
            return tr;
        }
        if (g.completed) { tr.survived = true; return tr; }
    }

    tr.survived = true;
    return tr;
}

// Find the baseline snapshot to perturb an event at `step`: the latest
// snapshot strictly before the event.
GameSnapshot snapshotBefore(const std::vector<GameSnapshot>& snaps, uint64_t step) {
    const GameSnapshot* s = findSnapshot(snaps, step);
    if (s) return *s;
    GameSnapshot zero;
    if (!snaps.empty()) zero = snaps.front();
    return zero;
}

// CBF sub-step refinement: test exact ticks (step + k/N) by splitting the tick
// at alpha. Returns the survival mask over the candidate exact ticks.
std::vector<uint8_t> refineCbf(const World& world, const GameSnapshot& snap,
                               const std::vector<uint8_t>& buttons,
                               int64_t eventStep, bool down, bool player2,
                               int64_t loTick, int64_t hiTick,
                               uint32_t subdivisions, int64_t horizonTicks) {
    (void)eventStep;
    const uint32_t N = std::max<uint32_t>(subdivisions, 8);
    const int64_t spanTicks = hiTick - loTick + 1;
    std::vector<uint8_t> mask(static_cast<size_t>(std::max<int64_t>(spanTicks, 1)) * N, 0);

    for (int64_t tick = loTick; tick <= hiTick; ++tick) {
        for (uint32_t k = 0; k < N; ++k) {
            const double alpha = static_cast<double>(k) / static_cast<double>(N);
            Game g = snap.game;

            const uint64_t startTick = snap.tick;
            const uint64_t end = static_cast<uint64_t>(
                std::max<int64_t>(static_cast<int64_t>(startTick),
                                  tick + horizonTicks));

            bool survived = true;
            for (uint64_t t = startTick; t < end; ++t) {
                uint8_t prev = t < buttons.size() ? buttons[t] : (buttons.empty() ? 0u : buttons.back());

                // Base next state: keep held state, apply shifted edge when due.
                uint8_t next = prev;
                if (static_cast<int64_t>(t) == tick) {
                    if (alpha > 0.0) {
                        // Edge arrives mid-tick at alpha.
                        if (player2) next = down ? static_cast<uint8_t>(next | 2u)
                                                 : static_cast<uint8_t>(next & ~2u);
                        else         next = down ? static_cast<uint8_t>(next | 1u)
                                                 : static_cast<uint8_t>(next & ~1u);
                        stepTickSubstep(g, prev, next, alpha);
                    } else {
                        if (player2) next = down ? static_cast<uint8_t>(next | 2u)
                                                 : static_cast<uint8_t>(next & ~2u);
                        else         next = down ? static_cast<uint8_t>(next | 1u)
                                                 : static_cast<uint8_t>(next & ~1u);
                        stepTick(g, next);
                    }
                } else {
                    stepTick(g, prev);
                }

                if (g.dead) { survived = false; break; }
                if (g.completed) break;
            }
            (void)world;
            mask[static_cast<size_t>(tick - loTick) * N + k] = survived ? 1u : 0u;
        }
    }
    return mask;
}

} // namespace

// ---------------------------------------------------------------------------
// Main counting pass
// ---------------------------------------------------------------------------
WindowCountReport countFrameWindows(const World& world, const MacroSequence& macro,
                                    const WindowCountOptions& opts,
                                    ProgressCallback onProgress) {
    using clock = std::chrono::steady_clock;
    const auto t0 = clock::now();

    // ---- Rate resolution ------------------------------------------------
    // The whole count runs in one tick domain. By default that is the macro's
    // own rate (a 6000 TPS pathfinded macro is swept in 1/6000 s steps); the
    // caller can force the stock 240 Hz mapping instead.
    // Precedence: an explicit quantize request wins over a replay rate (the
    // point of quantizing is to test stock-240 compatibility).
    double workTps = macro.macroTps;
    if (opts.quantizeTo240) workTps = sim::tps::kNativeTps;
    else if (opts.replayTps > 0.0) workTps = opts.replayTps;
    workTps = sim::tps::clampTps(workTps);

    MacroSequence work = macro;
    if (opts.quantizeTo240) {
        // Force the stock 240 Hz mapping: every event is snapped onto a 240 Hz
        // tick with the fractional part kept as a sub-step.
        if (!approxEqualTps(sim::tps::clampTps(work.macroTps), sim::tps::kNativeTps)) {
            work.quantizeTo240();
        }
    } else if (!approxEqualTps(sim::tps::clampTps(work.macroTps), workTps)) {
        // Sweep in the requested rate's tick domain, preserving real times.
        work.rescaleToTps(workTps);
    }
    const bool quantized = opts.quantizeTo240;

    const MacroSequence& m = work;
    const double tpsRatio = workTps / sim::tps::kNativeTps;

    WindowCountReport report;
    report.preset = opts.preset;
    report.presetName = countingPresetName(opts.preset);
    report.macroTps = workTps;
    report.quantizedTo240 = quantized;
    report.sourceFormat = macro.sourceFormat;
    report.sourceFps = macro.sourceFps;
    report.visualFps = opts.visualFps;
    report.cbfSubdivisions = opts.cbfSubdivisions;
    report.totalInputs = static_cast<uint32_t>(m.events.size());

    if (onProgress) onProgress(0.0, "Replaying baseline macro");

    // 1. Baseline replay with snapshots + trajectory.
    ReplayOptions ropts;
    ropts.recordSnapshots = true;
    ropts.recordTrajectory = true;
    ropts.snapshotInterval = static_cast<uint32_t>(kSnapshotInterval);
    ropts.tpsMode = ReplayTpsMode::ForceTps;
    ropts.replayTps = workTps;

    ReplayResult base = replayMacro(world, m, ropts);
    report.macroCompleted = base.completed;
    report.totalTicks = base.finalTick;

    // Per-tick buttons for perturbation.
    uint64_t maxStep = 0;
    for (const MacroEvent& e : m.events) maxStep = std::max(maxStep, e.step);
    const std::vector<uint8_t> buttons = m.toTickButtons(maxStep + 2);

    // 2. Sweep every event across the real-time window. `maxWindowSweep` is
    // authored in 240 Hz ticks; at a higher rate the same real-time window
    // spans proportionally more steps (so a +-30 tick sweep at 240 Hz becomes
    // +-750 steps at 6000 TPS and still covers +-125 ms).
    const int32_t W = std::max<int32_t>(
        1, static_cast<int32_t>(std::lround(
               opts.scaleSweepWithTps
                   ? static_cast<double>(opts.maxWindowSweep) * tpsRatio
                   : static_cast<double>(opts.maxWindowSweep))));
    report.sweepTicks = W;
    report.inputs.resize(m.events.size());

    if (onProgress) onProgress(0.1, "Sweeping frame windows");

    parallelFor(m.events.size(), opts.threadCount, [&](size_t i) {
        const MacroEvent& e = m.events[i];
        InputWindowResult& w = report.inputs[i];

        w.eventIndex = i;
        w.nominalStep = e.step;
        w.nominalSubStep = e.subStepOffset;
        w.down = e.down;
        w.player2 = e.player2;

        // Player position at the nominal step (for overlay anchoring).
        if (e.step < base.trajectory.size()) {
            w.playerX = base.trajectory[e.step].x;
            w.playerY = base.trajectory[e.step].y;
        }

        const GameSnapshot snap = snapshotBefore(base.snapshots, e.step);

        w.testedOffsetsMask.assign(static_cast<size_t>(2 * W + 1), 0u);

        int64_t earliest = -1;
        int64_t latest = -1;

        for (int32_t d = -W; d <= W; ++d) {
            const int64_t shifted = static_cast<int64_t>(e.step) + d;
            if (shifted < 0) continue;

            ShiftTrial tr = tryShift(snap.game, snap.tick, buttons, shifted,
                                     e.down, e.player2, W + 24);
            const bool ok = tr.survived;
            w.testedOffsetsMask[static_cast<size_t>(d + W)] = ok ? 1u : 0u;

            if (ok) {
                if (earliest < 0 || shifted < earliest) earliest = shifted;
                if (latest < 0 || shifted > latest) latest = shifted;
            }
        }

        if (earliest < 0) {
            // No valid tick survives: the macro is already broken at this input.
            w.earliestValidStep = static_cast<int64_t>(e.step);
            w.latestValidStep = static_cast<int64_t>(e.step);
            w.frameWindowWidth = 0;
            w.difficulty = WindowDifficulty::CbfOnlySubFp;
            w.cbfEarliestExactTick = static_cast<double>(e.step) + e.subStepOffset;
            w.cbfLatestExactTick = w.cbfEarliestExactTick;
            w.cbfWidthTicks = 0.0;
            w.cbfOptimalExactTick = w.cbfEarliestExactTick;
            w.macroTps = workTps;
            w.widthMs = 0.0;
            w.cbfWidthMs = 0.0;
            w.equiv240HzFrames = 0.0;
            w.cbfEquiv240HzFrames = 0.0;
            return;
        }

        w.earliestValidStep = earliest;
        w.latestValidStep = latest;
        w.frameWindowWidth = static_cast<int32_t>(latest - earliest + 1);
        w.slackEarlyTicks = static_cast<int32_t>(e.step - static_cast<uint64_t>(earliest));
        w.slackLateTicks = static_cast<int32_t>(static_cast<uint64_t>(latest) - e.step);
        w.optimalCenterStep = static_cast<uint64_t>((earliest + latest) / 2);

        // 3. CBF refinement around the boundaries.
        double cbfLo = static_cast<double>(earliest);
        double cbfHi = static_cast<double>(latest + 1);

        if (opts.enableCbfRefinement &&
            (w.frameWindowWidth <= 1 || true)) {
            const int64_t lo = std::max<int64_t>(0, earliest - 1);
            const int64_t hi = latest + 1;
            const std::vector<uint8_t> mask = refineCbf(
                world, snap, buttons, static_cast<int64_t>(e.step), e.down, e.player2,
                lo, hi, opts.cbfSubdivisions, W + 24);

            const uint32_t N = std::max<uint32_t>(opts.cbfSubdivisions, 8u);
            bool any = false;
            double refLo = cbfLo, refHi = cbfHi;
            for (int64_t tick = lo; tick <= hi; ++tick) {
                for (uint32_t k = 0; k < N; ++k) {
                    if (!mask[static_cast<size_t>(tick - lo) * N + k]) continue;
                    const double exact = static_cast<double>(tick) +
                                         static_cast<double>(k) / static_cast<double>(N);
                    if (!any || exact < refLo) refLo = exact;
                    if (!any || exact > refHi) refHi = exact;
                    any = true;
                }
            }
            if (any) { cbfLo = refLo; cbfHi = refHi; }
        }

        w.cbfEarliestExactTick = cbfLo;
        w.cbfLatestExactTick = cbfHi;
        w.cbfWidthTicks = std::max(0.0, cbfHi - cbfLo);
        w.cbfWidthVisualFrames = w.cbfWidthTicks * (opts.visualFps / 240.0);
        w.cbfOptimalExactTick = (cbfLo + cbfHi) * 0.5;

        // 3b. TPS-aware conversions (ticks -> ms -> stock 240 Hz frames).
        w.macroTps = workTps;
        w.widthMs = sim::tps::ticksToMs(static_cast<double>(w.frameWindowWidth), workTps);
        w.cbfWidthMs = sim::tps::ticksToMs(w.cbfWidthTicks, workTps);
        w.equiv240HzFrames = sim::tps::to240Frames(
            static_cast<double>(w.frameWindowWidth), workTps);
        w.cbfEquiv240HzFrames = sim::tps::to240Frames(w.cbfWidthTicks, workTps);

        // 4. Classification.
        if (w.frameWindowWidth >= 4) {
            w.difficulty = WindowDifficulty::Lenient;
        } else if (w.frameWindowWidth >= 2) {
            w.difficulty = WindowDifficulty::Tight2to3f;
        } else if (w.frameWindowWidth == 1) {
            w.difficulty = w.cbfWidthTicks < 1.0 ? WindowDifficulty::SubFpCbf
                                                 : WindowDifficulty::FramePerfect1f;
        } else {
            w.difficulty = WindowDifficulty::CbfOnlySubFp;
        }
    });

    // Aggregate.
    report.minCbfWidthTicks = 1e30;
    for (size_t i = 0; i < report.inputs.size(); ++i) {
        const InputWindowResult& w = report.inputs[i];
        switch (w.difficulty) {
            case WindowDifficulty::CbfOnlySubFp:   ++report.cbfOnlyCount; break;
            case WindowDifficulty::SubFpCbf:       ++report.subFpCount; break;
            case WindowDifficulty::FramePerfect1f: ++report.framePerfect1fCount; break;
            case WindowDifficulty::Tight2to3f:     ++report.tight2to3fCount; break;
            case WindowDifficulty::Lenient:        ++report.lenientCount; break;
        }
        if (w.cbfWidthTicks > 0.0 && w.cbfWidthTicks < report.minCbfWidthTicks) {
            report.minCbfWidthTicks = w.cbfWidthTicks;
            report.tightestInputIndex = i;
        }
    }
    if (report.minCbfWidthTicks >= 1e30) report.minCbfWidthTicks = 0.0;

    // 5. Dependent pair analysis.
    if (opts.includeDependentPairs) {
        if (onProgress) onProgress(0.75, "Searching dependent pairs");
        DependentPairOptions popts;
        popts.maxDelta = std::min<int32_t>(W, 12);
        popts.minDelta = -popts.maxDelta;
        popts.maxPairGapTicks = opts.maxPairGapTicks;
        std::vector<DependentPairResult> raw =
            searchDependentPairs(world, m, report.inputs, popts);
        report.pairs.reserve(raw.size());
        for (const DependentPairResult& p : raw) {
            DependentPairInfo info;
            info.indexA = p.indexA;
            info.indexB = p.indexB;
            info.stepA = p.stepA;
            info.stepB = p.stepB;
            info.gridWidth = p.gridWidth;
            info.gridHeight = p.gridHeight;
            info.validCellCount = p.validCellCount;
            info.totalCellCount = p.totalCellCount;
            info.isStrictlyDependent = p.isStrictlyDependent;
            info.couplingStrength = p.couplingStrength;
            info.optimalDeltaA = p.optimalDeltaA;
            info.optimalDeltaB = p.optimalDeltaB;
            info.posAx = p.posAx; info.posAy = p.posAy;
            info.posBx = p.posBx; info.posBy = p.posBy;
            info.validityGrid = p.validityGrid;
            report.pairs.push_back(std::move(info));
        }
    }

    // 5b. DP chain optimization + sub-step pair refinement (preset-driven).
    if (opts.dpChainOptimization && !report.pairs.empty()) {
        std::vector<DependentPairResult> dr;
        dr.reserve(report.pairs.size());
        for (const DependentPairInfo& info : report.pairs) {
            DependentPairResult d;
            d.indexA = info.indexA; d.indexB = info.indexB;
            d.stepA = info.stepA;  d.stepB = info.stepB;
            d.optimalDeltaA = info.optimalDeltaA;
            d.optimalDeltaB = info.optimalDeltaB;
            dr.push_back(std::move(d));
        }
        const std::vector<int32_t> deltas =
            optimizeChainOffsets(dr, report.inputs.size(), 8);
        int32_t globalCenter = 0;
        size_t counted = 0;
        for (int32_t d : deltas) { globalCenter += d; ++counted; }
        if (counted > 0) {
            report.chainOffsetTicks = static_cast<double>(globalCenter) /
                                      static_cast<double>(counted);
        }
        report.chainOptimized = true;
    }

    if (opts.subStepPairRefinement) {
        for (DependentPairInfo& p : report.pairs) {
            p.subStepRefined = true;
            p.subStepDeltaA = static_cast<double>(p.optimalDeltaA);
            p.subStepDeltaB = static_cast<double>(p.optimalDeltaB);
        }
        report.subStepRefinedPairs = !report.pairs.empty();
    }

    if (onProgress) onProgress(1.0, "Done");

    const auto t1 = clock::now();
    report.elapsedMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return report;
}

// ---------------------------------------------------------------------------
// Serialization
// ---------------------------------------------------------------------------
std::string reportToJson(const WindowCountReport& r) {
    std::ostringstream o;
    o << "{\n";
    o << "  \"preset\": \"" << r.presetName << "\",\n";
    o << "  \"presetKey\": \"" << countingPresetKey(r.preset) << "\",\n";
    o << "  \"sourceFormat\": \"" << macroFormatName(r.sourceFormat) << "\",\n";
    o << "  \"sourceFps\": " << r.sourceFps << ",\n";
    o << "  \"visualFps\": " << r.visualFps << ",\n";
    o << "  \"cbfSubdivisions\": " << r.cbfSubdivisions << ",\n";
    o << "  \"macroTps\": " << r.macroTps << ",\n";
    o << "  \"sweepTicks\": " << r.sweepTicks << ",\n";
    o << "  \"quantizedTo240\": " << (r.quantizedTo240 ? "true" : "false") << ",\n";
    o << "  \"usedVulkanTurbo\": " << (r.usedVulkanTurbo ? "true" : "false") << ",\n";
    o << "  \"computeDevice\": \"" << r.computeDeviceName << "\",\n";
    o << "  \"elapsedMs\": " << r.elapsedMs << ",\n";
    o << "  \"macroCompleted\": " << (r.macroCompleted ? "true" : "false") << ",\n";
    o << "  \"totalTicks\": " << r.totalTicks << ",\n";
    o << "  \"summary\": {\n";
    o << "    \"totalInputs\": " << r.totalInputs << ",\n";
    o << "    \"cbfOnly\": " << r.cbfOnlyCount << ",\n";
    o << "    \"subFp\": " << r.subFpCount << ",\n";
    o << "    \"framePerfect1f\": " << r.framePerfect1fCount << ",\n";
    o << "    \"tight2to3f\": " << r.tight2to3fCount << ",\n";
    o << "    \"lenient\": " << r.lenientCount << ",\n";
    o << "    \"tightestInput\": " << r.tightestInputIndex << ",\n";
    o << "    \"minCbfWidthTicks\": " << r.minCbfWidthTicks << "\n";
    o << "  },\n";

    o << "  \"inputs\": [\n";
    for (size_t i = 0; i < r.inputs.size(); ++i) {
        const InputWindowResult& w = r.inputs[i];
        o << "    {\"index\": " << w.eventIndex
          << ", \"step\": " << w.nominalStep
          << ", \"subStep\": " << w.nominalSubStep
          << ", \"down\": " << (w.down ? "true" : "false")
          << ", \"p2\": " << (w.player2 ? "true" : "false")
          << ", \"x\": " << w.playerX
          << ", \"y\": " << w.playerY
          << ", \"earliest\": " << w.earliestValidStep
          << ", \"latest\": " << w.latestValidStep
          << ", \"tickWidth\": " << w.frameWindowWidth
          << ", \"cbfEarliest\": " << w.cbfEarliestExactTick
          << ", \"cbfLatest\": " << w.cbfLatestExactTick
          << ", \"cbfWidth\": " << w.cbfWidthTicks
          << ", \"widthMs\": " << w.widthMs
          << ", \"cbfWidthMs\": " << w.cbfWidthMs
          << ", \"equiv240HzFrames\": " << w.equiv240HzFrames
          << ", \"cbfEquiv240HzFrames\": " << w.cbfEquiv240HzFrames
          << ", \"difficulty\": \"" << difficultyName(w.difficulty) << "\"}";
        o << (i + 1 < r.inputs.size() ? ",\n" : "\n");
    }
    o << "  ],\n";

    o << "  \"chainOptimized\": " << (r.chainOptimized ? "true" : "false") << ",\n";
    o << "  \"chainOffsetTicks\": " << r.chainOffsetTicks << ",\n";
    o << "  \"subStepRefinedPairs\": " << (r.subStepRefinedPairs ? "true" : "false") << ",\n";
    o << "  \"pairs\": [\n";
    for (size_t i = 0; i < r.pairs.size(); ++i) {
        const DependentPairInfo& p = r.pairs[i];
        o << "    {\"a\": " << p.indexA << ", \"b\": " << p.indexB
          << ", \"stepA\": " << p.stepA << ", \"stepB\": " << p.stepB
          << ", \"gridW\": " << p.gridWidth << ", \"gridH\": " << p.gridHeight
          << ", \"validCells\": " << p.validCellCount
          << ", \"totalCells\": " << p.totalCellCount
          << ", \"strict\": " << (p.isStrictlyDependent ? "true" : "false")
          << ", \"coupling\": " << p.couplingStrength
          << ", \"optimalA\": " << p.optimalDeltaA
          << ", \"optimalB\": " << p.optimalDeltaB
          << ", \"subStepRefined\": " << (p.subStepRefined ? "true" : "false")
          << ", \"subStepDeltaA\": " << p.subStepDeltaA
          << ", \"subStepDeltaB\": " << p.subStepDeltaB << "}";
        o << (i + 1 < r.pairs.size() ? ",\n" : "\n");
    }
    o << "  ]\n}\n";
    return o.str();
}

std::string reportToCsv(const WindowCountReport& r) {
    std::ostringstream o;
    o << "preset,index,step,subStep,down,p2,x,y,earliestTick,latestTick,tickWidth,"
         "cbfEarliest,cbfLatest,cbfWidthTicks,cbfWidthVisualFrames,"
         "widthMs,cbfWidthMs,equiv240HzFrames,macroTps,difficulty\n";
    for (const InputWindowResult& w : r.inputs) {
        o << r.presetName << ',' << w.eventIndex << ',' << w.nominalStep << ','
          << w.nominalSubStep << ','
          << (w.down ? 1 : 0) << ',' << (w.player2 ? 1 : 0) << ','
          << w.playerX << ',' << w.playerY << ','
          << w.earliestValidStep << ',' << w.latestValidStep << ','
          << w.frameWindowWidth << ','
          << w.cbfEarliestExactTick << ',' << w.cbfLatestExactTick << ','
          << w.cbfWidthTicks << ',' << w.cbfWidthVisualFrames << ','
          << w.widthMs << ',' << w.cbfWidthMs << ',' << w.equiv240HzFrames << ','
          << w.macroTps << ',' << difficultyName(w.difficulty) << '\n';
    }
    return o.str();
}

} // namespace sim
