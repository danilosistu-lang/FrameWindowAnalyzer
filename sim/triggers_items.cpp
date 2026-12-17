#include "sim/triggers.hpp"
#include "sim/world.hpp"

namespace sim {

bool itemComparePasses(const EffectState& fx, const TriggerDef& t) {
    const double v = fx.getItem(t.itemID, 0.0);
    const double c = static_cast<double>(t.countValue);
    switch (t.compareOp) {
        case 0: return v == c;
        case 1: return v > c;
        case 2: return v < c;
        case 3: return v >= c;
        case 4: return v <= c;
        case 5: return v != c;
        default: return false;
    }
}

void afterCountChange(Game& g, const TriggerDef& t, bool instant) {
    if (!instant && t.duration > 0.0) return;

    for (const TriggerDef& other : g.world->triggers) {
        if (other.id != ids::kTrigInstantCount && other.id != ids::kTrigItemCompare) continue;
        if (other.itemID != t.itemID) continue;
        if (!itemComparePasses(g.effects, other)) continue;
        fireToggleGroup(g, other.targetGroup, other.activateGroup);
    }
    g.effects.invalidateHash();
}

void fireCount(Game& g, const TriggerDef& t, bool instant) {
    g.effects.addItem(t.itemID, static_cast<double>(t.countValue));
    afterCountChange(g, t, instant);
}

void firePickup(Game& g, const TriggerDef& t) {
    g.effects.addItem(t.itemID, static_cast<double>(t.countValue));
    afterCountChange(g, t, true);
}

void fireItemEdit(Game& g, const TriggerDef& t) {
    g.effects.setItem(t.itemID, static_cast<double>(t.countValue));
    afterCountChange(g, t, true);
}

} // namespace sim
