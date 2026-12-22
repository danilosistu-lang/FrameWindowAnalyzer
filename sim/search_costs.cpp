#include "sim/search_internal.hpp"
#include "sim/object_ids.hpp"

#include <cmath>

namespace sim::search_internal {

// Node scoring: forward progress dominates; item goals and being on the ground
// add small biases; kill-zone proximity subtracts.
float scoreNode(const Context& ctx, const Game& g, uint32_t depth) {
    const double x = g.p1.s.x;
    const double y = g.p1.s.y;

    float score = static_cast<float>(x);

    // Item goals.
    if (ctx.opts && ctx.opts->inferItemGoals) {
        for (const auto& kv : ctx.itemGoals) {
            const double v = g.effects.getItem(kv.first, 0.0);
            if (kv.second > 0.0) {
                score += static_cast<float>(std::min(v / kv.second, 1.0)) * 25.0f;
            }
        }
    }

    // Grounded flight is cheap and stable; prefer it slightly.
    if (g.p1.s.onGround) score += 2.0f;

    // Kill-zone proximity.
    for (const KillZone& kz : ctx.killZones) {
        const double cx = (kz.xFrom + kz.xTo) * 0.5;
        const double cy = (kz.yFrom + kz.yTo) * 0.5;
        const double d = std::hypot(x - cx, y - cy);
        if (d < 60.0) score -= static_cast<float>(60.0 - d) * 0.5f;
    }

    // Pendulum modes: discourage inverted velocity near the ceiling far from
    // the floor (ship/wave stall protection).
    if (g.p1.s.mode == static_cast<uint8_t>(Gamemode::Ship) ||
        g.p1.s.mode == static_cast<uint8_t>(Gamemode::Ufo)) {
        if (std::abs(g.p1.s.vy) < 1e-6 && !g.p1.s.holding) score -= 1.0f;
    }

    // Depth tie-breaker: prefer deeper nodes on equal progress.
    score += static_cast<float>(depth) * 1e-4f;
    return score;
}

} // namespace sim::search_internal
