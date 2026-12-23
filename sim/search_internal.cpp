#include "sim/search_internal.hpp"
#include "sim/triggers.hpp"

#include <cmath>

namespace sim::search_internal {

StateKey quantize(const Game& g) {
    const PlayerState& s = g.p1.s;
    StateKey k;
    // Depth in the key: without it, at 6000 TPS ~19 consecutive steps
    // quantize to the same state and the memo rejects the whole beam.
    k.tick = g.tick;
    k.x = static_cast<int32_t>(std::lround(s.x));
    k.y = static_cast<int32_t>(std::floor(s.y / 2.0));
    k.vy = static_cast<int32_t>(std::floor(s.vy / 0.5));
    k.mode = s.mode;
    k.flags = 0;
    if (s.onGround)     k.flags |= 1u;
    if (s.gravity)      k.flags |= 2u;
    if (s.mini)         k.flags |= 4u;
    if (s.jumpBuffered) k.flags |= 8u;
    if (s.dashActive)   k.flags |= 16u;
    k.triggerHash = g.effects.computeHash();
    return k;
}

} // namespace sim::search_internal
