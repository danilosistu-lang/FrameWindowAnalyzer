#include "sim/tps.hpp"
#include "sim/macro_ir.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace sim {

namespace {

// Convert an exclusive timeline end without losing real time when the macro
// rate changes. Event sub-steps are handled separately below; an end is a
// whole-step boundary, so round to the nearest representable step.
uint64_t convertTimelineEnd(uint64_t step, double fromTps, double toTps) {
    if (step == 0) return 0;
    const long double scaled = static_cast<long double>(step) *
                               sim::tps::clampTps(toTps) / sim::tps::clampTps(fromTps);
    if (scaled <= 0.0L) return 0;
    const long double rounded = std::floor(scaled + 0.5L);
    const long double maxValue =
        static_cast<long double>(std::numeric_limits<uint64_t>::max());
    if (rounded >= maxValue) return std::numeric_limits<uint64_t>::max();
    return static_cast<uint64_t>(rounded);
}

} // namespace

// ---------------------------------------------------------------------------
// MacroSequence TPS operations
// ---------------------------------------------------------------------------
void MacroSequence::reinterpretAtTps(double newTps) {
    // Raw step mapping: the indices stay exactly as authored, only the rate
    // they are interpreted at changes. Real-time behaviour scales by
    // old/new, which is what the "Keep Native / Raw Step Mapping" toggle is
    // for when testing how a bot interprets a foreign-rate macro.
    macroTps = sim::tps::clampTps(newTps);
    nativeStepMapping = true;
}

void MacroSequence::rescaleToTps(double targetTps) {
    const double fromTps = sim::tps::clampTps(macroTps);
    const double toTps = sim::tps::clampTps(targetTps);
    if (!(toTps > 0.0)) return;

    if (fromTps == toTps) {
        // Still a well-defined operation: nothing moves.
        macroTps = toTps;
        nativeStepMapping = true;
        return;
    }

    // Map through exact time. `exactTimeMs` is the only quantity that is
    // preserved; both the integer step and the fractional sub-step are then
    // recomputed from it at the target rate.
    std::vector<MacroEvent> out;
    out.reserve(events.size());
    for (const MacroEvent& e : events) {
        const double exactTicks = e.exactTick();          // at fromTps
        const double timeMs = sim::tps::ticksToMs(exactTicks, fromTps);
        const double newTicks = sim::tps::msToTicks(timeMs, toTps);

        MacroEvent n = e;
        const double floorTicks = std::floor(newTicks + 1e-9);
        n.step = static_cast<uint64_t>(std::max(0.0, floorTicks));
        double frac = newTicks - floorTicks;
        if (frac < 0.0) frac = 0.0;
        // Guard against a residual that rounds up to 1.0 (= next tick).
        if (frac >= 1.0 - 1e-9) {
            ++n.step;
            frac = 0.0;
        }
        n.subStepOffset = frac;
        n.timestampSec = timeMs / 1000.0;
        out.push_back(n);
    }

    // Stable sort on (step, subStep) keeps same-tick press/release ordering
    // deterministic; the original insertion order is the tie-breaker.
    std::stable_sort(out.begin(), out.end(), [](const MacroEvent& a, const MacroEvent& b) {
        if (a.step != b.step) return a.step < b.step;
        return a.subStepOffset < b.subStepOffset;
    });

    events = std::move(out);
    if (endStep) endStep = convertTimelineEnd(*endStep, fromTps, toTps);
    macroTps = toTps;
    nativeStepMapping = false;
}

void MacroSequence::quantizeTo240() {
    // Snap onto stock 240 Hz ticks. The exact *time* of every event is the
    // invariant: it is read out at the macro's own rate, then converted into a
    // 240 Hz tick plus a sub-step fraction. Events keep their real ordering and
    // nothing is lost — window counting and CBF replay still see exactly where
    // inside the tick the input lands.
    const double fromTps = sim::tps::clampTps(macroTps);

    std::vector<MacroEvent> out;
    out.reserve(events.size());
    for (const MacroEvent& e : events) {
        const double timeMs = sim::tps::ticksToMs(e.exactTick(), fromTps);
        const double newTicks = sim::tps::msToTicks(timeMs, sim::tps::kNativeTps);

        MacroEvent n = e;
        const double floorTicks = std::floor(newTicks + 1e-9);
        n.step = static_cast<uint64_t>(std::max(0.0, floorTicks));
        double frac = newTicks - floorTicks;
        if (frac < 0.0) frac = 0.0;
        if (frac >= 1.0 - 1e-9) { ++n.step; frac = 0.0; }
        n.subStepOffset = frac;
        n.timestampSec = timeMs / 1000.0;
        out.push_back(n);
    }

    std::stable_sort(out.begin(), out.end(), [](const MacroEvent& a, const MacroEvent& b) {
        if (a.step != b.step) return a.step < b.step;
        return a.subStepOffset < b.subStepOffset;
    });

    events = std::move(out);
    if (endStep) endStep = convertTimelineEnd(*endStep, fromTps, sim::tps::kNativeTps);
    macroTps = sim::tps::kNativeTps;
    nativeStepMapping = false;
}

} // namespace sim
