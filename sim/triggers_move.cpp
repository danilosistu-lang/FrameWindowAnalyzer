#include "sim/triggers.hpp"
#include "sim/world.hpp"

#include <algorithm>
#include <cmath>

namespace sim {

namespace {
double evalEase(int32_t easing, double t) {
    if (easing >= 100) return easeBack(easing - 100, t);
    return easeValue(easing, t);
}
} // namespace

// Advance every live command and write interpolated results into the runtime.
void stepMoveCommands(Game& g, double dt) {
    for (auto& c : g.effects.commands) {
        if (!c.active || c.follow) continue;

        c.elapsed = std::min(c.elapsed + dt, c.duration);
        const double raw = c.duration > 0.0 ? gdClamp(c.elapsed / c.duration, 0.0, 1.0) : 1.0;
        const double k = c.duration > 0.0 ? evalEase(c.easing, raw) : 1.0;

        if (const std::vector<uint32_t>* members = g.world->groupMembers(c.targetGroup)) {
            for (uint32_t idx : *members) {
                if (idx >= g.runtime.size()) continue;
                auto& r = g.runtime[idx];

                if (c.fromOffsetX != c.toOffsetX || c.fromOffsetY != c.toOffsetY) {
                    r.offset.x = gdLerp(c.fromOffsetX, c.toOffsetX, k);
                    r.offset.y = gdLerp(c.fromOffsetY, c.toOffsetY, k);
                }
                if (c.fromRotation != c.toRotation) {
                    r.rotation = gdLerp(c.fromRotation, c.toRotation, k);
                }
                if (c.fromScaleX != c.toScaleX || c.fromScaleY != c.toScaleY) {
                    r.scaleX = gdLerp(c.fromScaleX, c.toScaleX, k);
                    r.scaleY = gdLerp(c.fromScaleY, c.toScaleY, k);
                }
                if (c.fromAlpha != c.toAlpha) {
                    r.alpha = gdLerp(c.fromAlpha, c.toAlpha, k);
                }
            }
        }

        if (c.elapsed >= c.duration) c.active = false;
    }
    g.effects.invalidateHash();
}

static void startGroupCommand(Game& g, const TriggerDef& t,
                              double toOffsetX, double toOffsetY,
                              double toRotation, double toScaleX, double toScaleY,
                              double toAlpha, bool isMove, bool isRotate,
                              bool isScale, bool isAlpha) {
    if (const std::vector<uint32_t>* members = g.world->groupMembers(t.targetGroup)) {
        for (uint32_t idx : *members) {
            if (idx >= g.runtime.size()) continue;
            auto& r = g.runtime[idx];

            if (t.duration <= 0.0) {
                if (isMove) { r.offset.x += toOffsetX; r.offset.y += toOffsetY; }
                if (isRotate) r.rotation += toRotation;
                if (isScale) { r.scaleX *= toScaleX; r.scaleY *= toScaleY; }
                if (isAlpha) r.alpha = toAlpha;
                continue;
            }

            MoveCommand c;
            c.targetGroup = t.targetGroup;
            c.duration = t.duration;
            c.easing = t.easing;
            c.active = true;
            if (isMove) {
                c.fromOffsetX = r.offset.x; c.fromOffsetY = r.offset.y;
                c.toOffsetX = r.offset.x + toOffsetX; c.toOffsetY = r.offset.y + toOffsetY;
            } else {
                c.fromOffsetX = r.offset.x; c.fromOffsetY = r.offset.y;
                c.toOffsetX = r.offset.x; c.toOffsetY = r.offset.y;
            }
            if (isRotate) {
                c.fromRotation = r.rotation;
                c.toRotation = r.rotation + toRotation;
            } else {
                c.fromRotation = r.rotation;
                c.toRotation = r.rotation;
            }
            if (isScale) {
                c.fromScaleX = r.scaleX; c.fromScaleY = r.scaleY;
                c.toScaleX = r.scaleX * toScaleX; c.toScaleY = r.scaleY * toScaleY;
            } else {
                c.fromScaleX = r.scaleX; c.fromScaleY = r.scaleY;
                c.toScaleX = r.scaleX; c.toScaleY = r.scaleY;
            }
            if (isAlpha) {
                c.fromAlpha = r.alpha;
                c.toAlpha = toAlpha;
            } else {
                c.fromAlpha = r.alpha;
                c.toAlpha = r.alpha;
            }
            g.effects.addCommand(c);
        }
    }
    g.effects.invalidateHash();
}

void fireMove(Game& g, const TriggerDef& t) {
    startGroupCommand(g, t, t.moveX, t.moveY, 0.0, 1.0, 1.0, 1.0,
                      true, false, false, false);
}

void fireRotate(Game& g, const TriggerDef& t) {
    startGroupCommand(g, t, 0.0, 0.0, t.rotationDeg, 1.0, 1.0, 1.0,
                      false, true, false, false);
}

void fireScale(Game& g, const TriggerDef& t) {
    startGroupCommand(g, t, 0.0, 0.0, 0.0, t.scaleX, t.scaleY, 1.0,
                      false, false, true, false);
}

void fireAlpha(Game& g, const TriggerDef& t) {
    startGroupCommand(g, t, 0.0, 0.0, 0.0, 1.0, 1.0, t.alpha,
                      false, false, false, true);
}

} // namespace sim
