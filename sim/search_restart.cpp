#include "sim/search_internal.hpp"
#include "sim/tps.hpp"

#include <algorithm>

namespace sim::search_internal {

// Decision-zone prefix holding: when the beam collapses to a single state, the
// prefix up to the current layer is held and the search restarts past the trap.
bool shouldRestart(const Context& ctx, uint32_t tick) {
    if (!ctx.opts) return false;
    if (tick == 0) return false;
    if (!ctx.opts->enableBackoff) return false;
    // Restart when the beam is nearly extinct (hold decisions exhausted).
    return ctx.beam.size() <= 1;
}

std::vector<uint8_t> extractPlan(const Context& ctx, uint32_t finalNodeIndex) {
    std::vector<uint8_t> plan;
    if (finalNodeIndex >= ctx.beam.size()) return plan;

    for (auto link = ctx.beam[finalNodeIndex].chain; link; link = link->prev) {
        plan.push_back(link->action);
    }
    std::reverse(plan.begin(), plan.end());
    return plan;
}

MacroSequence planToMacro(const Context& ctx, const std::vector<uint8_t>& plan,
                          uint64_t startTick) {
    // The plan's steps are *search* steps, so the emitted macro is tagged with
    // whatever rate the search ran at (240 for a stock solve, 6000 for a high
    // TPS solve). Downstream counting / playback / rendering then all replay at
    // exactly that rate.
    const double tps = ctx.opts ? sim::tps::clampTps(ctx.opts->targetTps)
                                : sim::tps::kNativeTps;
    MacroSequence m;
    m.sourceFormat = MacroFormat::Unknown;
    m.sourceFps = tps;
    m.macroTps = tps;
    m.name = "APT Solved";

    bool p1 = false, p2 = false;
    for (size_t i = 0; i < plan.size(); ++i) {
        const uint8_t b = plan[i];
        const bool np1 = (b & 1u) != 0;
        const bool np2 = (b & 2u) != 0;
        if (np1 != p1) {
            MacroEvent e; e.step = startTick + i; e.down = np1; e.player2 = false;
            e.timestampSec = static_cast<double>(e.step) / tps;
            m.events.push_back(e);
        }
        if (np2 != p2) {
            MacroEvent e; e.step = startTick + i; e.down = np2; e.player2 = true;
            e.timestampSec = static_cast<double>(e.step) / tps;
            m.events.push_back(e);
        }
        p1 = np1; p2 = np2;
    }

    // A plan can be valid without any button transition (for example, an
    // all-no-input flat level). Keep its simulated end so the macro does not
    // collapse to a zero-length, empty result. Ordinary macros retain their
    // existing event-derived span.
    if (m.events.empty() && !plan.empty()) {
        m.endStep = startTick + static_cast<uint64_t>(plan.size());
    }
    return m;
}

} // namespace sim::search_internal
