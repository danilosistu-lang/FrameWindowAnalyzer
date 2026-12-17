#include "sim/world.hpp"
#include "sim/triggers.hpp"

#include <algorithm>
#include <cmath>

namespace sim {

namespace {

// Dispatch the button edge for one player and run its physics + collision.
// `dt` is the scaled step delta (kPhysicsStepDt * g.stepScale).
bool stepPlayer(Game& g, Player& pl, bool held, bool pressedThisTick, bool releasedThisTick,
                double dt) {
    if (!pl.s.alive) return false;

    // Edge dispatch.
    if (pressedThisTick)  pl.onPress();
    if (releasedThisTick) pl.onRelease();
    pl.s.holding = held;

    // Kinematics.
    pl.stepPhysics(dt, pl.s.onGround);

    // Triggerable objects along the path (portals, pads) and orbs on press.
    checkPointActivations(g, pl, pressedThisTick);

    // Collision: solids resolve position, hazards kill.
    CollideResult cr = collidePlayer(g, pl);
    if (cr.died) {
        return false;
    }

    updateRotation(pl, dt);
    return true;
}

// Process triggers whose hitbox the player overlaps this tick.
void processTouchedTriggers(Game& g) {
    const Player& pl = g.p1;
    const double halfP = pl.hitboxSize() * 0.5;

    SmallVec<uint32_t, 32> hits;
    g.world->queryPoint({pl.s.x, pl.s.y}, halfP, hits);

    for (uint32_t idx : hits) {
        const ObjectDef& o = g.world->objects[idx];
        if (o.kind != ObjectKind::Trigger || o.triggerIndex < 0) continue;
        const TriggerDef& t = g.world->triggers[static_cast<size_t>(o.triggerIndex)];
        if (!t.touchTriggered) continue;

        const double dx = pl.s.x - t.x;
        const double dy = pl.s.y - t.y;
        if (std::fabs(dx) <= 15.0 + halfP && std::fabs(dy) <= 15.0 + halfP) {
            fireTrigger(g, t);
        }
    }
}

// Delayed spawns that reach zero this tick.
void processDueSpawns(Game& g, double dt) {
    auto& spawns = g.effects.spawns;
    for (size_t i = 0; i < spawns.size();) {
        SpawnEntry& s = spawns[i];
        s.remaining -= dt;
        if (s.remaining <= 0.0) {
            if (s.triggerIndex < g.world->triggers.size()) {
                fireTrigger(g, g.world->triggers[s.triggerIndex]);
            }
            spawns.erase(spawns.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
}

} // namespace

bool stepTick(Game& g, uint8_t buttons) {
    if (g.dead || g.completed) return !g.dead;

    // Step delta: 0.25 * timeWarp at stock 240 Hz, scaled by 240/tps for
    // bypass replay so one step is always exactly 1/tps seconds of simulated
    // time.
    const double dt = kPhysicsStepDt * g.stepScale * g.effects.timeWarp;

    const uint8_t prev = g.prevButtons;
    const uint8_t changed = static_cast<uint8_t>(prev ^ buttons);
    const bool p1Down   = (buttons & 1u) != 0;
    const bool p2Down   = (buttons & 2u) != 0;

    const bool p1Pressed   = (changed & 1u) && p1Down;
    const bool p1Released  = (changed & 1u) && !p1Down;
    const bool p2Pressed   = (changed & 2u) && p2Down;
    const bool p2Released  = (changed & 2u) && !p2Down;

    // 1. Trigger pre-work: advance area triggers that are active this tick.
    for (const TriggerDef& t : g.world->triggers) {
        if (t.id == ids::kTrigAreaMove || t.id == ids::kTrigAreaRotate ||
            t.id == ids::kTrigAreaScale) {
            fireArea(g, t, dt);
        }
    }

    // 2. Edge-triggered button dispatch + 3./4. timers, move & area actions.
    stepMoveCommands(g, dt);
    stepFollowCommands(g, dt);
    processDueSpawns(g, dt);

    // 5. Collision blocks / touch triggers.
    processTouchedTriggers(g);

    // 6. Player physics & collision.
    bool alive = stepPlayer(g, g.p1, p1Down, p1Pressed, p1Released, dt);
    if (!alive) {
        g.dead = true;
        g.deathTick = g.tick;
        g.p1.s.alive = false;
        g.prevButtons = buttons;
        ++g.tick;
        return false;
    }

    if (g.dualActive) {
        if (!g.p2.s.alive) {
            g.p2.s.x = g.p1.s.x;
            g.p2.s.y = g.p1.s.y;
            g.p2.s.alive = true;
        }
        alive = stepPlayer(g, g.p2, p2Down, p2Pressed, p2Released, dt);
        if (!alive) {
            g.dead = true;
            g.deathTick = g.tick;
            g.prevButtons = buttons;
            ++g.tick;
            return false;
        }
    }

    // 7. Trigger end-of-tick: spawn housekeeping.
    if (g.effects.spawns.empty()) g.effects.invalidateHash();
    (void)g.effects.computeHash();

    // 8. Camera update.
    updateCamera(g, dt);

    // 9. Completion check: level end or End trigger.
    const double endX = g.world->header.levelLength - 300.0 / g.cameraZoom;
    if (g.endTriggerFired || g.p1.s.x >= endX) {
        g.completed = true;
    }

    g.prevButtons = buttons;
    ++g.tick;
    return true;
}

} // namespace sim
