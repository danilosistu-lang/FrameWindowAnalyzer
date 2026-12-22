#include "sim/search_internal.hpp"
#include "sim/object_ids.hpp"

#include <algorithm>
#include <cmath>

namespace sim::search_internal {

// Missed-portal debt: whenever the player passes a speed/mode portal without
// the corresponding state transition, record the tick as outstanding debt.
void detectPortalDebt(Context& ctx, const Game& g) {
    if (!ctx.world) return;

    const double px = g.p1.s.x;
    const double half = g.p1.hitboxSize() * 0.5;

    for (const ObjectDef& o : ctx.world->objects) {
        if (o.kind != ObjectKind::Portal) continue;
        const double dx = px - static_cast<double>(o.x);
        if (std::abs(dx) > half + static_cast<double>(o.w) * 0.5 + 4.0) continue;

        const bool isMode = (o.portalType == static_cast<uint8_t>(PortalType::Mode));
        const bool isSpeed = (o.portalType == static_cast<uint8_t>(PortalType::SpeedPortal));
        if (!isMode && !isSpeed) continue;

        bool satisfied = true;
        if (isMode) satisfied = (g.p1.s.mode == o.modeNew);
        if (isSpeed) satisfied = (g.p1.s.speed == o.speedNew);

        if (!satisfied) {
            if (std::find(ctx.debtTicks.begin(), ctx.debtTicks.end(), g.tick) ==
                ctx.debtTicks.end()) {
                ctx.debtTicks.push_back(g.tick);
            }
        }
    }
}

} // namespace sim::search_internal
