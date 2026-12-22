#include "sim/triggers.hpp"
#include "sim/world.hpp"

namespace sim {

void fireCollision(Game& g, const TriggerDef& t) {
    if (const std::vector<uint32_t>* members = g.world->groupMembers(t.targetGroup)) {
        for (uint32_t idx : *members) {
            if (idx >= g.runtime.size()) continue;
            g.runtime[idx].collidable = t.activateGroup;
        }
    }
    g.effects.invalidateHash();
}

void fireTouch(Game& g, const TriggerDef& t) {
    const double px = g.p1.s.x, py = g.p1.s.y;
    const double half = g.p1.hitboxSize() * 0.5;
    const bool inside = px + half >= t.x - 15.0 && px - half <= t.x + 15.0 &&
                        py + half >= t.y - 15.0 && py - half <= t.y + 15.0;
    if (!inside) return;
    fireToggleGroup(g, t.targetGroup, t.activateGroup);
}

} // namespace sim
