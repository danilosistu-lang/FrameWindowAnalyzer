#pragma once

// Player kinematics for all 8 gamemodes, bit-exact to GD 2.2081.

#include "sim/gd.hpp"

namespace sim {

struct Player {
    PlayerState s;

    // Derived helpers -----------------------------------------------------
    [[nodiscard]] double speedUnitsPerTick() const noexcept;
    [[nodiscard]] double hitboxSize() const noexcept;      // 30.0 or mini 0.6x
    [[nodiscard]] double innerHitboxSize() const noexcept; // 0.9 * hitbox
    [[nodiscard]] double gravitySign() const noexcept { return s.gravity ? -1.0 : 1.0; }
    [[nodiscard]] Gamemode mode() const noexcept { return static_cast<Gamemode>(s.mode); }

    void resetPosition(double startX, double startY) noexcept;

    // Mode transitions apply GD's exact impulse rules.
    void setMode(Gamemode m) noexcept;
    void setSpeed(Speed sp) noexcept;
    void flipGravity() noexcept;
    void setMini(bool m) noexcept;

    // Input handling at a physics tick edge.
    void onPress() noexcept;
    void onRelease() noexcept;

    // Per-tick physics integration (physics.cpp). Returns false on death.
    void stepPhysics(double dt, bool solidBelow);

private:
    void stepCube(double dt) noexcept;
    void stepShip(double dt) noexcept;
    void stepBall(double dt) noexcept;
    void stepUfo(double dt) noexcept;
    void stepWave(double dt) noexcept;
    void stepRobot(double dt) noexcept;
    void stepSpider(double dt) noexcept;
    void stepSwing(double dt) noexcept;
};

} // namespace sim
