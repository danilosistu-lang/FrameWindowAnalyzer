#include "player_state.hpp"

#include <cmath>

namespace fwa {

sim::PlayerState capturePlayerState(PlayerObject* player) {
    sim::PlayerState s;
    if (!player) return s;

    s.x = player->getPositionX();
    s.y = player->getPositionY();
    s.vy = player->m_yVelocity;

    // Map PlayerObject modes onto the sim enum.
    if (player->m_isShip)        s.mode = static_cast<uint8_t>(sim::Gamemode::Ship);
    else if (player->m_isBird)   s.mode = static_cast<uint8_t>(sim::Gamemode::Ufo);
    else if (player->m_isBall)   s.mode = static_cast<uint8_t>(sim::Gamemode::Ball);
    else if (player->m_isDart)   s.mode = static_cast<uint8_t>(sim::Gamemode::Wave);
    else if (player->m_isRobot)  s.mode = static_cast<uint8_t>(sim::Gamemode::Robot);
    else if (player->m_isSpider) s.mode = static_cast<uint8_t>(sim::Gamemode::Spider);
    else if (player->m_isSwing)  s.mode = static_cast<uint8_t>(sim::Gamemode::Swing);
    else                         s.mode = static_cast<uint8_t>(sim::Gamemode::Cube);

    if (player->m_speedMultiplier <= 0.8f)       s.speed = static_cast<uint8_t>(sim::Speed::Slow);
    else if (player->m_speedMultiplier <= 1.0f)  s.speed = static_cast<uint8_t>(sim::Speed::Normal);
    else if (player->m_speedMultiplier <= 1.2f)  s.speed = static_cast<uint8_t>(sim::Speed::Fast);
    else if (player->m_speedMultiplier <= 1.5f)  s.speed = static_cast<uint8_t>(sim::Speed::Faster);
    else                                         s.speed = static_cast<uint8_t>(sim::Speed::Fastest);

    s.gravity = player->m_isUpsideDown;
    s.mini = player->m_vehicleSize < 0.8f;
    s.onGround = player->m_isOnGround;
    s.alive = !player->m_isDead;
    s.holding = player->m_holdingButtons[1];

    return s;
}

DesyncReport compareStates(const sim::PlayerState& a, const sim::PlayerState& b,
                           double posTolerance, double vyTolerance) {
    DesyncReport r;
    r.dx = std::abs(a.x - b.x);
    r.dy = std::abs(a.y - b.y);
    r.dvy = std::abs(a.vy - b.vy);
    r.modeMismatch = a.mode != b.mode ? 1 : 0;
    r.groundMismatch = a.onGround != b.onGround ? 1 : 0;

    r.desynced = (r.dx > posTolerance || r.dy > posTolerance || r.dvy > vyTolerance ||
                  r.modeMismatch != 0 || r.groundMismatch != 0);
    return r;
}

} // namespace fwa
