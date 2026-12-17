#include "sim/triggers.hpp"
#include "sim/world.hpp"

namespace sim {

void fireCamera(Game& g, const TriggerDef& t) {
    switch (t.id) {
        case ids::kTrigCamStatic:
            g.cameraStaticX = t.x;
            g.cameraStaticY = t.y;
            break;
        case ids::kTrigCamZoom:
            g.cameraStaticZoom = gdClamp(t.scaleX, 0.1, 4.0);
            break;
        case ids::kTrigCamOffset:
            g.cameraStaticX = g.p1.s.x + t.moveX;
            g.cameraStaticY = g.p1.s.y + t.moveY;
            break;
        default:
            break;
    }
}

void fireTimeWarp(Game& g, const TriggerDef& t) {
    g.effects.timeWarp = gdClamp(t.timeWarp, kMinTimeWarp, kMaxTimeWarp);
    g.effects.invalidateHash();
}

bool executeRandomTrigger(Game& g, const TriggerDef& t) {
    const int32_t roll = g.effects.rng.next15();
    const double chance = gdClamp(t.chancePercent, 0.0, 100.0) / 100.0;
    (void)t.randomSeed;
    return static_cast<double>(roll) / 32767.0 < chance;
}

void executeEndTrigger(Game& g) {
    g.endTriggerFired = true;
}

} // namespace sim
