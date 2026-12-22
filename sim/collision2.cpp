#include "sim/world.hpp"

#include <algorithm>
#include <cmath>

namespace sim {

namespace {

void applyOrb(Player& pl, OrbType t) {
    switch (t) {
        case OrbType::Yellow:
        case OrbType::Pink:
        case OrbType::Red:
            pl.s.vy = pl.gravitySign() * kJumpImpulseCube *
                      (t == OrbType::Yellow ? 1.0 : (t == OrbType::Pink ? 0.8 : 1.35));
            pl.s.onGround = false;
            break;
        case OrbType::Blue:
            pl.flipGravity();
            pl.s.vy = pl.gravitySign() * 6.0;
            pl.s.onGround = false;
            break;
        case OrbType::Green:
            pl.flipGravity();
            pl.s.vy = pl.gravitySign() * kJumpImpulseUfo;
            break;
        case OrbType::Black:
            pl.s.vy = pl.gravitySign() * kJumpImpulseCube * 1.5;
            pl.s.jumpBuffered = false;
            break;
        case OrbType::DashOrange:
        case OrbType::DashBlack:
            pl.s.dashActive = true;
            pl.s.vy = pl.gravitySign() * 8.0;
            break;
        case OrbType::Spider:
            pl.s.vy = pl.gravitySign() * 10.0;
            break;
        case OrbType::Toggle:
            pl.flipGravity();
            break;
        default:
            break;
    }
}

void applyPad(Player& pl, PadType t) {
    switch (t) {
        case PadType::Yellow: pl.s.vy = pl.gravitySign() * kJumpImpulseCube * 1.4; break;
        case PadType::Pink:   pl.s.vy = pl.gravitySign() * kJumpImpulseUfo; break;
        case PadType::Red:    pl.s.vy = pl.gravitySign() * kJumpImpulseCube * 1.75; break;
        case PadType::Blue:   pl.flipGravity(); pl.s.vy = pl.gravitySign() * 9.0; break;
        case PadType::Spider: pl.s.vy = pl.gravitySign() * 12.0; break;
        default: break;
    }
    pl.s.onGround = false;
}

} // namespace

void activateObject(Game& g, Player& pl, uint32_t idx) {
    const ObjectDef& o = g.world->objects[idx];
    switch (o.kind) {
        case ObjectKind::Orb:
            applyOrb(pl, static_cast<OrbType>(o.orbType));
            break;
        case ObjectKind::Pad:
            applyPad(pl, static_cast<PadType>(o.padType));
            break;
        case ObjectKind::Portal:
            switch (static_cast<PortalType>(o.portalType)) {
                case PortalType::Mode:
                    pl.setMode(static_cast<Gamemode>(o.modeNew));
                    break;
                case PortalType::Size:
                    pl.setMini(o.mini);
                    break;
                case PortalType::SpeedPortal:
                    pl.setSpeed(static_cast<Speed>(o.speedNew));
                    break;
                case PortalType::Gravity:
                    if (pl.s.gravity != o.flipGravity) pl.flipGravity();
                    break;
                case PortalType::Dual:
                    g.dualActive = o.dualOn;
                    break;
                case PortalType::Mirror:
                    break;
                case PortalType::Teleport:
                    pl.s.x = static_cast<double>(o.x);
                    pl.s.y = static_cast<double>(o.y);
                    break;
                default:
                    break;
            }
            break;
        default:
            break;
    }
}

void checkPointActivations(Game& g, Player& pl, bool pressedThisTick) {
    const double halfP = pl.hitboxSize() * 0.5;
    SmallVec<uint32_t, 32> hits;
    g.world->queryPoint({pl.s.x, pl.s.y}, halfP * 0.5, hits);

    for (uint32_t idx : hits) {
        const ObjectDef& o = g.world->objects[idx];
        const double dx = pl.s.x - static_cast<double>(o.x);
        const double dy = pl.s.y - static_cast<double>(o.y);
        const double rr = halfP + static_cast<double>(o.w) * 0.5;
        if (dx * dx + dy * dy > rr * rr) continue;

        if (o.kind == ObjectKind::Portal || o.kind == ObjectKind::Pad) {
            activateObject(g, pl, idx);
        } else if (o.kind == ObjectKind::Orb && pressedThisTick) {
            activateObject(g, pl, idx);
        }
    }
}

} // namespace sim
