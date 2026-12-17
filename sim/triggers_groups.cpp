#include "sim/triggers.hpp"
#include "sim/world.hpp"

namespace sim {

void fireToggleGroup(Game& g, int32_t group, bool activate) {
    if (group <= 0) return;
    if (const std::vector<uint32_t>* members = g.world->groupMembers(group)) {
        for (uint32_t idx : *members) {
            if (idx >= g.runtime.size()) continue;
            g.runtime[idx].toggled = activate;
            g.runtime[idx].collidable = activate;
        }
    }
    g.effects.invalidateHash();
}

void fireToggle(Game& g, const TriggerDef& t) {
    fireToggleGroup(g, t.targetGroup, t.activateGroup);
}

void fireSpawn(Game& g, const TriggerDef& t) {
    if (t.duration <= 0.0) {
        fireTrigger(g, t); // spawn with 0 delay executes instantly
        return;
    }
    SpawnEntry s;
    s.triggerIndex = static_cast<uint32_t>(&t - g.world->triggers.data());
    s.delay = t.duration;
    s.remaining = t.duration;
    g.effects.spawns.push_back(s);
    g.effects.invalidateHash();
}

void fireStop(Game& g, const TriggerDef& t) {
    g.effects.removeCommandsForGroup(t.targetGroup, false);
}

void firePause(Game& g, const TriggerDef& t) {
    g.effects.removeCommandsForGroup(t.targetGroup, true);
}

void fireResume(Game& g, const TriggerDef& t) {
    g.effects.resumeCommandsForGroup(t.targetGroup);
}

} // namespace sim
