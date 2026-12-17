#include "sim/triggers.hpp"
#include "sim/world.hpp"

namespace sim {

void fireTrigger(Game& g, const TriggerDef& t) {
    switch (t.id) {
        case ids::kTrigMove:         fireMove(g, t); break;
        case ids::kTrigRotate:       fireRotate(g, t); break;
        case ids::kTrigFollow:
        case ids::kTrigPlayerFollow: fireFollow(g, t, true); break;
        case ids::kTrigAdvFollow:    fireFollow(g, t, true); break;
        case ids::kTrigAlpha:        fireAlpha(g, t); break;
        case ids::kTrigToggle:       fireToggle(g, t); break;
        case ids::kTrigSpawn:        fireSpawn(g, t); break;
        case ids::kTrigStop:         fireStop(g, t); break;
        case ids::kTrigPause:        firePause(g, t); break;
        case ids::kTrigResume:       fireResume(g, t); break;
        case ids::kTrigCount:        fireCount(g, t, false); break;
        case ids::kTrigInstantCount: fireCount(g, t, true); break;
        case ids::kTrigPickup:       firePickup(g, t); break;
        case ids::kTrigItemEdit:     fireItemEdit(g, t); break;
        case ids::kTrigItemCompare:
            if (itemComparePasses(g.effects, t))
                fireToggleGroup(g, t.targetGroup, t.activateGroup);
            break;
        case ids::kTrigCollision:
        case ids::kTrigInstantCol:   fireCollision(g, t); break;
        case ids::kTrigTouch:        fireTouch(g, t); break;
        case ids::kTrigAreaMove:
        case ids::kTrigAreaRotate:
        case ids::kTrigAreaScale:    fireArea(g, t, 0.0); break;
        case ids::kTrigAreaStop:     fireStop(g, t); break;
        case ids::kTrigAreaFade:
        case ids::kTrigAreaTint:     break;
        case ids::kTrigCamStatic:
        case ids::kTrigCamZoom:
        case ids::kTrigCamOffset:
        case ids::kTrigCamMode:      fireCamera(g, t); break;
        case ids::kTrigTimeWarp:     fireTimeWarp(g, t); break;
        case ids::kTrigRandom:
            if (executeRandomTrigger(g, t))
                fireToggleGroup(g, t.targetGroup, t.activateGroup);
            break;
        case ids::kTrigEnd:          executeEndTrigger(g); break;
        default: break;
    }
    g.effects.invalidateHash();
}

} // namespace sim
