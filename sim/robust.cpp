#include "sim/robust.hpp"

#include <cmath>

namespace sim {

MacroSequence robustifyPlan(const World& world, const MacroSequence& macro,
                            const RobustifyOptions& opts) {
    MacroSequence out = macro;

    WindowCountOptions wopts;
    wopts.maxWindowSweep = opts.maxShiftTicks;
    wopts.cbfSubdivisions = opts.subdivisions;
    wopts.enableCbfRefinement = false;   // width measurement only
    wopts.includeDependentPairs = false;
    wopts.useVulkan = false;

    WindowCountReport report = countFrameWindows(world, macro, wopts);
    if (!report.macroCompleted) {
        // Do not touch a macro that does not complete: any shift could break it.
        return macro;
    }

    // The count ran in the macro's own tick domain; the shift limits and
    // width threshold are authored in 240 Hz ticks, so convert them.
    const double tpsRatio = report.macroTps > 0.0 ? report.macroTps / 240.0 : 1.0;
    const int64_t maxShiftSteps = std::max<int64_t>(
        1, std::lround(static_cast<double>(opts.maxShiftTicks) * tpsRatio));
    const double minWidthSteps = opts.minWidthTicks * tpsRatio;

    for (size_t i = 0; i < out.events.size() && i < report.inputs.size(); ++i) {
        const InputWindowResult& w = report.inputs[i];
        if (static_cast<double>(w.frameWindowWidth) < minWidthSteps) continue;
        if (w.frameWindowWidth <= 0) continue;

        const int64_t center = (w.earliestValidStep + w.latestValidStep) / 2;
        MacroEvent& e = out.events[i];
        const int64_t nominal = static_cast<int64_t>(e.step);
        int64_t delta = center - nominal;
        delta = std::max<int64_t>(delta, -maxShiftSteps);
        delta = std::min<int64_t>(delta, maxShiftSteps);
        if (delta == 0) continue;

        e.step = static_cast<uint64_t>(nominal + delta);
        if (static_cast<int64_t>(e.step) != nominal) {
            e.timestampSec = static_cast<double>(e.step) / report.macroTps +
                             e.subStepOffset / report.macroTps;
        }
    }

    // Re-sort after shifting; then re-verify, reverting if completion broke.
    std::stable_sort(out.events.begin(), out.events.end(),
        [](const MacroEvent& a, const MacroEvent& b) {
            return a.step < b.step ||
                   (a.step == b.step && a.subStepOffset < b.subStepOffset);
        });

    ReplayOptions ro;
    ro.recordSnapshots = false;
    ro.recordTrajectory = false;
    ReplayResult check = replayMacro(world, out, ro);
    if (!check.completed) return macro;

    return out;
}

} // namespace sim
