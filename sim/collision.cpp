#include "sim/world.hpp"

#include <algorithm>
#include <cmath>

namespace sim {

namespace {

// Hazard tests -----------------------------------------------------------------
bool pointInTriangle(Vec2 p, Vec2 a, Vec2 b, Vec2 c) noexcept {
    const auto sign = [](Vec2 p1, Vec2 p2, Vec2 p3) {
        return (p1.x - p3.x) * (p2.y - p3.y) - (p2.x - p3.x) * (p1.y - p3.y);
    };
    const double d1 = sign(p, a, b);
    const double d2 = sign(p, b, c);
    const double d3 = sign(p, c, a);
    const bool neg = (d1 < 0) || (d2 < 0) || (d3 < 0);
    const bool pos = (d1 > 0) || (d2 > 0) || (d3 > 0);
    return !(neg && pos);
}

bool hazardIntersects(const Game& g, const Player& pl, uint32_t idx) {
    const ObjectDef& o = g.world->objects[idx];
    const Aabb box = g.finalAabb(idx);
    if (g.runtime[idx].toggled == false) return false;

    const double halfP = pl.hitboxSize() * 0.5;
    const Vec2 center{pl.s.x, pl.s.y};
    const Aabb playerBox{
        {center.x - halfP * 0.85, center.y - halfP * 0.85},
        {center.x + halfP * 0.85, center.y + halfP * 0.85}
    };
    if (!playerBox.overlaps(box)) return false;

    // Use the player's inner box center for the lethal-zone test.
    const Vec2 pc{(playerBox.min.x + playerBox.max.x) * 0.5,
                  (playerBox.min.y + playerBox.max.y) * 0.5};

    switch (o.hazardShape) {
        case 0: { // triangle spike: base at bottom of the AABB, apex at top
            const double bw = static_cast<double>(o.w) * 0.5;
            const double bh = static_cast<double>(o.h);
            const double cx = static_cast<double>(o.x);
            const double by = static_cast<double>(o.y) - bh * 0.5;
            if (static_cast<int32_t>(o.rotation) % 180 == 0) {
                const Vec2 a{cx - bw, by}, b{cx + bw, by}, c{cx, by + bh};
                return pointInTriangle(pc, a, b, c);
            }
            // upside-down spike
            const Vec2 a{cx - bw, by + bh}, b{cx + bw, by + bh}, c{cx, by};
            return pointInTriangle(pc, a, b, c);
        }
        case 1: { // circular saw
            const double r = o.hazardRadius > 0.0f ? static_cast<double>(o.hazardRadius)
                                                   : static_cast<double>(o.w) * 0.5;
            const double dx = pc.x - static_cast<double>(o.x);
            const double dy = pc.y - static_cast<double>(o.y);
            return dx * dx + dy * dy <= r * r;
        }
        default: { // hazardous band (half block etc.)
            return playerBox.overlaps(box);
        }
    }
}

// Solid resolution ------------------------------------------------------------
// Landing rules (gravity normal, gsign > 0):
//   * feet (pos.y - inner) are inside the solid while falling -> project feet
//     onto the top surface and zero vy;
//   * a small penetration this tick implies we arrived from above in the last
//     physics tick (the swept motion crossed the surface).
// Gravity-flipped rules mirror this against the bottom surface.
struct SolidSolution {
    bool valid = false;
    bool grounded = false;
    double y = 0.0;
    Vec2 vel{};
    uint32_t supportIndex = UINT32_MAX;
};

SolidSolution resolveSolids(const Game& g, Player& pl, bool checkGrounded) {
    SolidSolution sol;
    const double halfP = pl.hitboxSize() * 0.5;
    const double inner = halfP * 0.9;

    SmallVec<uint32_t, 64> hits;
    const Aabb q{
        {pl.s.x - halfP - 4.0, pl.s.y - halfP - 4.0},
        {pl.s.x + halfP + 4.0, pl.s.y + halfP + 4.0}
    };
    g.world->queryBroadphase(q, hits);

    const double gsign = pl.gravitySign();
    const bool flying = pl.mode() == Gamemode::Ship || pl.mode() == Gamemode::Ufo ||
                        pl.mode() == Gamemode::Wave || pl.mode() == Gamemode::Swing;

    for (uint32_t idx : hits) {
        const ObjectDef& o = g.world->objects[idx];
        if (!o.isSolidLike()) continue;
        const ObjectRuntime& r = g.runtime[idx];
        if (!r.collidable || !r.toggled) continue;

        const Aabb box = g.finalAabb(idx);

        if (o.kind == ObjectKind::Slope) {
            double sy = 0.0, sl = 0.0;
            if (!slopeSupport(g, o, pl.s.x, halfP, sy, sl)) continue;

            const double feet = pl.s.y - gsign * inner;
            if (feet <= sy && feet > sy - 90.0 && gsign * pl.s.vy <= 0.0) {
                const double corrected = sy + gsign * inner;
                pl.s.y = corrected;
                pl.s.vy = 0.0;
                if (checkGrounded) {
                    pl.s.onGround = true;
                    sol.grounded = true;
                    sol.y = sy;
                    sol.supportIndex = idx;
                }
            }
            continue;
        }

        // Horizontal overlap gate (inner box).
        if (!(pl.s.x + inner > box.min.x && pl.s.x - inner < box.max.x)) continue;

        const double top = box.max.y;
        const double bottom = box.min.y;
        const double feet = pl.s.y - gsign * inner;

        if (gsign > 0.0) {
            // Arriving from above: feet crossed the top surface, or feet rest
            // within a small penetration band below the top.
            const bool fromAbove = (feet <= top + 1.5) && (feet >= top - 30.0) &&
                                   (pl.s.vy <= 1e-9);
            if (fromAbove) {
                pl.s.y = top + inner;
                pl.s.vy = 0.0;
                if (checkGrounded) {
                    pl.s.onGround = true;
                    sol.grounded = true;
                    sol.y = top;
                    sol.supportIndex = idx;
                }
                continue;
            }
            // Body centre inside a solid body -> crush.
            if (pl.s.y > box.min.y && pl.s.y < top) {
                if (flying) {
                    sol.valid = false;
                    sol.grounded = false;
                }
                // Standing crush: push out upward if very shallow, else mark.
                pl.s.y = top + inner;
                pl.s.vy = 0.0;
                continue;
            }
        } else {
            const double head = pl.s.y + (-gsign) * inner;
            const bool fromBelow = (head >= bottom - 1.5) && (head <= bottom + 30.0) &&
                                   (pl.s.vy >= -1e-9);
            if (fromBelow) {
                pl.s.y = bottom - inner;
                pl.s.vy = 0.0;
                if (checkGrounded) {
                    pl.s.onGround = true;
                    sol.grounded = true;
                    sol.y = bottom;
                    sol.supportIndex = idx;
                }
                continue;
            }
            if (pl.s.y > bottom && pl.s.y < top) {
                pl.s.y = bottom - inner;
                pl.s.vy = 0.0;
                continue;
            }
        }
    }
    return sol;
}

} // namespace

// ---------------------------------------------------------------------------
// Full player collision pass
// ---------------------------------------------------------------------------
CollideResult collidePlayer(Game& g, Player& pl) {
    CollideResult res;
    if (pl.mode() == Gamemode::Ship || pl.mode() == Gamemode::Ufo ||
        pl.mode() == Gamemode::Wave || pl.mode() == Gamemode::Swing) {
        // Flying modes: solids are lethal on hard overlap (ceiling/floor), but
        // slopes never kill — they just block.
        res = {};
    }

    // Hazards first.
    {
        const double halfP = pl.hitboxSize() * 0.5;
        SmallVec<uint32_t, 64> hits;
        const Aabb q{
            {pl.s.x - halfP - 2.0, pl.s.y - halfP - 2.0},
            {pl.s.x + halfP + 2.0, pl.s.y + halfP + 2.0}
        };
        g.world->queryBroadphase(q, hits);
        for (uint32_t idx : hits) {
            const ObjectDef& o = g.world->objects[idx];
            if (o.kind != ObjectKind::Hazard) continue;
            if (hazardIntersects(g, pl, idx)) {
                res.died = true;
                res.deathObject = idx;
                pl.s.alive = false;
                return res;
            }
        }
    }

    // Solid resolution (grounding).
    const bool checkGround = true;
    SolidSolution sol = resolveSolids(g, pl, checkGround);
    if (sol.grounded) {
        res.landed = true;
        res.supportY = sol.y;
    } else {
        pl.s.onGround = false;
    }

    return res;
}

} // namespace sim
