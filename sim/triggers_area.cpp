#include "sim/triggers.hpp"
#include "sim/world.hpp"

#include <cmath>

namespace sim {

void fireArea(Game& g, const TriggerDef& t, double dt) {
    const double areaW = std::fabs(t.scaleX);
    const double areaH = std::fabs(t.scaleY);
    const double px = g.p1.s.x;
    const double py = g.p1.s.y;

    const bool inside = std::fabs(px - t.x) <= areaW * 0.5 &&
                        std::fabs(py - t.y) <= areaH * 0.5;
    if (!inside) return;

    const std::vector<uint32_t>* members = g.world->groupMembers(t.targetGroup);
    if (!members) return;

    const double step = dt > 0.0 ? dt : 1.0 / 240.0;
    for (uint32_t idx : *members) {
        if (idx >= g.runtime.size()) continue;
        auto& r = g.runtime[idx];
        if (t.id == ids::kTrigAreaMove) {
            r.offset.x += t.moveX * step;
            r.offset.y += t.moveY * step;
        } else if (t.id == ids::kTrigAreaRotate) {
            r.rotation += t.rotationDeg * step;
        } else if (t.id == ids::kTrigAreaScale) {
            r.scaleX *= 1.0 + (t.scaleX >= 0.0 ? 0.01 : -0.01);
            r.scaleY *= 1.0 + (t.scaleY >= 0.0 ? 0.01 : -0.01);
        }
    }
    g.effects.invalidateHash();
}

} // namespace sim
