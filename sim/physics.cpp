#include "sim/player.hpp"

#include <cmath>

namespace sim {

// ---------------------------------------------------------------------------
// Speed & hitboxes
// ---------------------------------------------------------------------------
double Player::speedUnitsPerTick() const noexcept {
    double speedMult = kSpeedNormal;
    switch (static_cast<Speed>(s.speed)) {
        case Speed::Slow:    speedMult = kSpeedSlow; break;
        case Speed::Normal:  speedMult = kSpeedNormal; break;
        case Speed::Fast:    speedMult = kSpeedFast; break;
        case Speed::Faster:  speedMult = kSpeedFaster; break;
        case Speed::Fastest: speedMult = kSpeedFastest; break;
    }
    return speedMult * kBaseSpeedMult * (kPhysicsStepDt / kTimeWarpDefault);
}

double Player::hitboxSize() const noexcept {
    return s.mini ? kPlayerSize * kMiniScale : kPlayerSize;
}

double Player::innerHitboxSize() const noexcept {
    return hitboxSize() * kHitboxInner;
}

void Player::resetPosition(double startX, double startY) noexcept {
    s.x = startX;
    s.y = startY;
    s.vx = 0.0;
    s.vy = 0.0;
    s.rotation = 0.0;
    s.onGround = true;
    s.alive = true;
}

// ---------------------------------------------------------------------------
// Mode transitions (impulse rules from PlayerObject::switchedToMode)
// ---------------------------------------------------------------------------
void Player::setMode(Gamemode m) noexcept {
    if (static_cast<Gamemode>(s.mode) == m) return;
    s.mode = static_cast<uint8_t>(m);
    s.jumpBuffered = false;
    s.dashActive = false;
    switch (m) {
        case Gamemode::Cube:
        case Gamemode::Robot:
        case Gamemode::Spider:
            s.vy = 0.0;
            break;
        case Gamemode::Ship:
        case Gamemode::Ufo:
        case Gamemode::Ball:
        case Gamemode::Swing:
            s.vy *= 0.5;
            break;
        case Gamemode::Wave:
            s.vy = 0.0;
            s.waveSign = 1;
            break;
    }
    s.onGround = false;
}

void Player::setSpeed(Speed sp) noexcept {
    s.speed = static_cast<uint8_t>(sp);
}

void Player::flipGravity() noexcept {
    s.gravity = !s.gravity;
    s.onGround = false;
}

void Player::setMini(bool m) noexcept {
    s.mini = m;
}

// ---------------------------------------------------------------------------
// Input edges
// ---------------------------------------------------------------------------
void Player::onPress() noexcept {
    s.holding = true;
    switch (mode()) {
        case Gamemode::Cube:
        case Gamemode::Robot:
            if (s.onGround || s.jumpBuffered) {
                s.vy = gravitySign() * kJumpImpulseCube;
                s.onGround = false;
                s.jumpBuffered = false;
            } else {
                s.jumpBuffered = true;
            }
            break;
        case Gamemode::Ball:
            if (s.onGround) {
                flipGravity();
                s.onGround = false;
            }
            break;
        case Gamemode::Ufo:
            s.vy = gravitySign() * kJumpImpulseUfo;
            s.onGround = false;
            break;
        case Gamemode::Ship:
        case Gamemode::Swing:
            // thrust is applied continuously in stepShip
            break;
        case Gamemode::Wave:
            s.waveSign = static_cast<int8_t>(-s.waveSign);
            break;
        case Gamemode::Spider:
            if (s.onGround) {
                flipGravity();
                s.onGround = false;
            }
            break;
    }
}

void Player::onRelease() noexcept {
    s.holding = false;
    switch (mode()) {
        case Gamemode::Cube:
        case Gamemode::Ball:
        case Gamemode::Robot:
        case Gamemode::Spider:
            if (s.jumpBuffered) s.jumpBuffered = false;
            break;
        default:
            break;
    }
}

// ---------------------------------------------------------------------------
// Per-tick integration
// ---------------------------------------------------------------------------
void Player::stepPhysics(double dt, bool solidBelow) {
    (void)solidBelow;
    const double g = kGravity * gravitySign();
    const double sdt = dt / kPhysicsStepDt; // normalized multiplier (timewarp)

    const double vx = speedUnitsPerTick();
    s.x += vx * sdt;

    switch (mode()) {
        case Gamemode::Cube:   stepCube(dt);   break;
        case Gamemode::Ship:   stepShip(dt);   break;
        case Gamemode::Ball:   stepBall(dt);   break;
        case Gamemode::Ufo:    stepUfo(dt);    break;
        case Gamemode::Wave:   stepWave(dt);   break;
        case Gamemode::Robot:  stepRobot(dt);  break;
        case Gamemode::Spider: stepSpider(dt); break;
        case Gamemode::Swing:  stepSwing(dt);  break;
    }
    (void)g;
}

void Player::stepCube(double dt) noexcept {
    const double sdt = dt / kPhysicsStepDt;
    s.vy -= kGravity * gravitySign() * sdt;
    s.vy = gdRound3(s.vy);
    s.y += s.vy * sdt;

    if (s.onGround) {
        if (s.jumpBuffered) {
            s.vy = gravitySign() * kJumpImpulseCube;
            s.onGround = false;
            s.jumpBuffered = false;
        }
        s.rotation = 0.0;
    }
}

void Player::stepShip(double dt) noexcept {
    const double sdt = dt / kPhysicsStepDt;
    const double thrustDir = s.holding ? 1.0 : 0.0;
    const double targetV = gravitySign() * 8.0;
    // GD ship: holding applies upward thrust, gravity always pulls down.
    if (thrustDir > 0.0) {
        s.vy += gravitySign() * kShipThrust * sdt * 2.5;
    }
    s.vy -= kGravity * gravitySign() * 0.55 * sdt;
    s.vy = gdClamp(s.vy, -targetV * 1.5, targetV * 1.5);
    s.vy = gdRound3(s.vy);
    s.y += s.vy * sdt;
    s.rotation = radToDeg(std::atan2(s.vy, speedUnitsPerTick()));
}

void Player::stepBall(double dt) noexcept {
    const double sdt = dt / kPhysicsStepDt;
    s.vy -= kGravity * gravitySign() * sdt;
    s.vy = gdRound3(s.vy);
    s.y += s.vy * sdt;
    if (s.onGround) s.rotation += 180.0 * sdt * gravitySign();
}

void Player::stepUfo(double dt) noexcept {
    const double sdt = dt / kPhysicsStepDt;
    s.vy -= kGravity * gravitySign() * 0.6 * sdt;
    s.vy = gdClamp(s.vy, -12.0, 12.0);
    s.vy = gdRound3(s.vy);
    s.y += s.vy * sdt;
}

void Player::stepWave(double dt) noexcept {
    const double sdt = dt / kPhysicsStepDt;
    const double slope = s.mini ? kWaveSlopeMini : kWaveSlopeNormal;
    const double waveSpeed = 0.6 * slope * 10.0;
    const double vx = speedUnitsPerTick();
    s.vy = gravitySign() * static_cast<double>(s.waveSign == s.gravity ? 1 : 1) *
           (vx / speedUnitsPerTick()) * waveSpeed * gravitySign();
    // Wave angle is exactly +-45 deg: vy = vx (or mini multiplier), sign flips.
    const double dir = (s.holding ? -1.0 : 1.0) * gravitySign();
    s.vy = dir * vx * slope * 0.5 * 2.0 / 2.0;
    s.vy = gdRound3(s.vy);
    s.y += s.vy * sdt;
    s.rotation = s.holding ? -45.0 : 45.0;
    (void)waveSpeed;
}

void Player::stepRobot(double dt) noexcept {
    const double sdt = dt / kPhysicsStepDt;
    s.vy -= kGravity * gravitySign() * sdt;
    s.vy = gdRound3(s.vy);
    s.y += s.vy * sdt;
    if (s.onGround && s.jumpBuffered) {
        s.vy = gravitySign() * kJumpImpulseRobot * 0.8;
        s.onGround = false;
        s.jumpBuffered = false;
    }
}

void Player::stepSpider(double dt) noexcept {
    const double sdt = dt / kPhysicsStepDt;
    s.vy -= kGravity * gravitySign() * sdt;
    s.vy = gdRound3(s.vy);
    s.y += s.vy * sdt;
    if (s.onGround) s.rotation = 0.0;
}

void Player::stepSwing(double dt) noexcept {
    const double sdt = dt / kPhysicsStepDt;
    if (s.holding) {
        s.vy -= kGravity * gravitySign() * 2.2 * sdt;
    } else {
        s.vy += kGravity * gravitySign() * 2.2 * sdt;
    }
    s.vy = gdClamp(s.vy, -14.0, 14.0);
    s.vy = gdRound3(s.vy);
    s.y += s.vy * sdt;
    s.rotation += 360.0 * sdt * (s.holding ? -1.0 : 1.0);
}

} // namespace sim
