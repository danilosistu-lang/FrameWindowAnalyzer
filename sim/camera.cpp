#include "sim/world.hpp"

#include <algorithm>

namespace sim {

void updateCamera(Game& g, double dt) {
    (void)dt;

    const Player& pl = g.p1;
    const double targetX = pl.s.x;
    const double targetY = pl.s.y;

    // Free camera follows the player with the classic GD offset.
    const double followX = g.cameraStaticX + (targetX - g.cameraStaticX) * 0.35;
    const double followY = g.cameraStaticY + (targetY - g.cameraStaticY) * 0.35;
    g.cameraX = std::min(followX, targetX);
    g.cameraY = followY;
    g.cameraZoom = g.cameraStaticZoom;
}

} // namespace sim
