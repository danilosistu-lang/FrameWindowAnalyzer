#include "sim/world.hpp"

#include <cmath>

namespace sim {

void updateRotation(Player& pl, double dt) {
    const double sdt = dt / kPhysicsStepDt;

    switch (pl.mode()) {
        case Gamemode::Cube:
            if (!pl.s.onGround) {
                pl.s.rotation += 360.0 * sdt * (pl.s.gravity ? -1.0 : 1.0);
                if (pl.s.rotation > 180.0) pl.s.rotation -= 360.0;
                if (pl.s.rotation < -180.0) pl.s.rotation += 360.0;
            }
            break;
        case Gamemode::Ball:
            if (!pl.s.onGround) {
                pl.s.rotation += 360.0 * sdt * (pl.s.gravity ? -1.0 : 1.0);
            }
            break;
        case Gamemode::Robot:
            if (!pl.s.onGround) {
                pl.s.rotation += 270.0 * sdt * (pl.s.gravity ? -1.0 : 1.0);
            }
            break;
        case Gamemode::Spider:
            pl.s.rotation = 0.0;
            break;
        case Gamemode::Ship:
        case Gamemode::Ufo:
        case Gamemode::Swing: {
            const double target = radToDeg(std::atan2(pl.s.vy, pl.speedUnitsPerTick())) * 0.5;
            pl.s.rotation = gdLerp(pl.s.rotation, target, 0.25);
            break;
        }
        case Gamemode::Wave:
            pl.s.rotation = pl.s.holding ? -45.0 : 45.0;
            break;
    }
}

} // namespace sim
