#include "sim/triggers.hpp"
#include "sim/world.hpp"

#include <cmath>
#include <algorithm>

namespace sim {

void fireFollow(Game& g, const TriggerDef& t, bool playerFollow) {
    MoveCommand c;
    c.targetGroup = t.targetGroup;
    c.duration = t.duration;
    c.follow = true;
    c.followPlayer1 = playerFollow;
    c.followSpeed = t.followSpeed;
    c.maxSpeed = t.maxSpeed;
    c.followDelay = t.followDelay;
    c.followDelayTimer = t.followDelay;
    c.easing = t.easing;
    c.active = true;
    g.effects.addCommand(c);
}

void stepFollowCommands(Game& g, double dt) {
    const Player& pl = g.p1;

    for (auto& c : g.effects.commands) {
        if (!c.active || !c.follow) continue;

        if (c.followDelayTimer > 0.0) {
            c.followDelayTimer -= dt;
            continue;
        }

        const std::vector<uint32_t>* members = g.world->groupMembers(c.targetGroup);
        if (!members) continue;

        for (uint32_t idx : *members) {
            if (idx >= g.runtime.size()) continue;
            auto& r = g.runtime[idx];
            const double objX = static_cast<double>(g.world->objects[idx].x) + r.offset.x;
            const double objY = static_cast<double>(g.world->objects[idx].y) + r.offset.y;
            double stepX = (pl.s.x - objX) * c.followSpeed * dt * 4.0;
            double stepY = (pl.s.y - objY) * c.followSpeed * dt * 4.0;
            if (c.maxSpeed > 0.0) {
                stepX = gdClamp(stepX, -c.maxSpeed, c.maxSpeed);
                stepY = gdClamp(stepY, -c.maxSpeed, c.maxSpeed);
            }
            r.offset.x += stepX;
            r.offset.y += stepY;
        }
    }
    g.effects.invalidateHash();
}

} // namespace sim
