#pragma once

// Core shared enums & POD types of the deterministic GD 2.2081 simulator.

#include <cstdint>
#include <string>
#include <vector>

#include "sim/gdmath.hpp"

namespace sim {

// ---------------------------------------------------------------------------
// Game modes / speeds / player states
// ---------------------------------------------------------------------------
enum class Gamemode : uint8_t {
    Cube = 0,
    Ship,
    Ball,
    Ufo,
    Wave,
    Robot,
    Spider,
    Swing
};

enum class Speed : uint8_t {
    Slow = 0,
    Normal,
    Fast,
    Faster,
    Fastest
};

enum class ObjectKind : uint8_t {
    Solid = 0,
    Slope,
    Hazard,
    Orb,
    Pad,
    Portal,
    Trigger,
    Decoration,
    EndWall
};

enum class OrbType : uint8_t {
    None = 0,
    Yellow, Pink, Red, Blue, Green, Black,
    DashOrange, DashBlack, Spider, Toggle
};

enum class PadType : uint8_t {
    None = 0,
    Yellow, Pink, Red, Blue, Spider
};

enum class PortalType : uint8_t {
    None = 0,
    Mode,       // sets gamemode (modeNew valid)
    Size,       // mini / normal
    SpeedPortal,
    Gravity,
    Dual,
    Mirror,
    Teleport
};

// One object of the level world, packed for both CPU sim and GPU upload.
struct ObjectDef {
    int32_t id = 0;
    ObjectKind kind = ObjectKind::Solid;

    // World-space center and size (for solids/slopes: the bounding box).
    float x = 0.0f, y = 0.0f;
    float w = 0.0f, h = 0.0f;
    float rotation = 0.0f;      // degrees

    // Slope surface description: base height at left edge + rise over width.
    float slopeBaseY = 0.0f;
    float slopeRise = 0.0f;
    bool  slopeFlipped = false; // "\" vs "/"

    // Hazard shape: 0 = spike (triangle), 1 = saw/circle, 2 = rectangular band
    uint8_t hazardShape = 0;
    float   hazardRadius = 0.0f;

    // Orb/pad/portal parameters
    uint8_t orbType = 0;
    uint8_t padType = 0;
    uint8_t portalType = 0;
    uint8_t modeNew = 0;        // Gamemode target for Mode portals
    uint8_t speedNew = 0;       // Speed target for SpeedPortal
    bool    flipGravity = false; // Gravity portal target
    bool    mini = false;       // Size portal: mini on/off
    bool    dualOn = false;
    bool    mirrored = false;

    // Trigger binding (index into World::triggers) or -1.
    int32_t triggerIndex = -1;

    // Group editors (2.2): groups this object belongs to.
    std::vector<uint16_t> groups;

    bool isSolidLike() const noexcept {
        return kind == ObjectKind::Solid || kind == ObjectKind::Slope;
    }
};

// One executable trigger instance (simplified GroupCommandObject2 model).
struct TriggerDef {
    uint16_t id = 0;            // sim::ids trigger id
    int32_t  objectIndex = -1;  // owning ObjectDef

    double   x = 0.0, y = 0.0;
    double   duration = 0.0;    // seconds
    bool     touchTriggered = false;
    bool     spawnTriggered = false;

    int32_t  targetGroup = 0;
    int32_t  centerGroup = 0;

    // Move/Rotate parameters
    double   moveX = 0.0, moveY = 0.0;
    double   rotationDeg = 0.0;
    double   scaleX = 1.0, scaleY = 1.0;
    double   alpha = 1.0;

    // Follow parameters
    double   followSpeed = 1.0;
    double   maxSpeed = 0.0;
    double   followDelay = 0.0;
    double   followEasing = 0.0;

    // Spawn / control parameters
    double   spawnDelay = 0.0;

    // Counter / item parameters
    int32_t  itemID = 0;
    int32_t  countValue = 0;
    int32_t  compareOp = 0;     // 0 ==, 1 >, 2 <, 3 >=, 4 <=, 5 !=
    bool     multiTrigger = false;

    // Toggle / control
    int32_t  toggleGroup = 0;
    bool     activateGroup = true;

    // Easing (18 GD easing functions, index into easing table)
    int32_t  easing = 0;

    // Random trigger
    int32_t  randomSeed = 0;
    bool     randomChance = false;
    double   chancePercent = 100.0;

    // Time warp target
    double   timeWarp = 1.0;

    // Generic key/value bag for 2.2 advanced properties (kept small).
    std::string raw;
};

// Player render/game state (both CPU ticks and GPU snapshots use this layout).
struct PlayerState {
    double x = 0.0, y = 0.0;
    double vx = 0.0, vy = 0.0;
    double rotation = 0.0;

    uint8_t mode = 0;           // Gamemode
    uint8_t speed = 1;          // Speed
    bool    gravity = false;    // true = flipped (upside down)
    bool    mini = false;
    bool    onGround = false;
    bool    jumpBuffered = false;
    bool    dashActive = false;
    bool    holding = false;
    bool    alive = true;

    // Wave slope state: sign of last wave segment (+1 / -1)
    int8_t  waveSign = 1;

    // Spider/ball flip cooldowns
    double  cooldown = 0.0;
};

} // namespace sim
