#include "sim/search_internal.hpp"

#include <algorithm>
#include <cmath>

namespace sim::search_internal {

void recordKillZone(Context& ctx, const Game& deathState, uint32_t radius) {
    KillZone kz;
    kz.xFrom = static_cast<int32_t>(deathState.p1.s.x) - static_cast<int32_t>(radius);
    kz.xTo = static_cast<int32_t>(deathState.p1.s.x) + static_cast<int32_t>(radius);
    kz.yFrom = static_cast<int32_t>(deathState.p1.s.y) - static_cast<int32_t>(radius);
    kz.yTo = static_cast<int32_t>(deathState.p1.s.y) + static_cast<int32_t>(radius);
    kz.hits = 1;

    for (KillZone& existing : ctx.killZones) {
        if (existing.xFrom == kz.xFrom && existing.xTo == kz.xTo) {
            ++existing.hits;
            return;
        }
    }
    if (ctx.killZones.size() < 4096) ctx.killZones.push_back(kz);
}

bool isKillZone(const Context& ctx, double x, double y) {
    for (const KillZone& kz : ctx.killZones) {
        if (x >= kz.xFrom && x <= kz.xTo && y >= kz.yFrom && y <= kz.yTo) return true;
    }
    return false;
}

uint32_t adaptiveBeamWidth(const Context& ctx) {
    // Widen the beam when the failure rate is high (net of the reserve).
    const uint32_t base = ctx.opts ? ctx.opts->beamWidth : 150;
    uint64_t hits = 0;
    for (const KillZone& kz : ctx.killZones) hits += kz.hits;
    const uint32_t widen = static_cast<uint32_t>(std::min<uint64_t>(hits, base));
    return base + widen;
}

} // namespace sim::search_internal
