#pragma once

// The deterministic level world: geometry + triggers + spatial acceleration,
// and the mutable Game state stepped by stepTick().

#include <cstdint>
#include <vector>
#include <string>

#include "sim/gd.hpp"
#include "sim/player.hpp"
#include "sim/containers.hpp"
#include "sim/triggers.hpp"

namespace sim {

struct WorldHeader {
    double levelLength = 10000.0;
    double startX = 0.0, startY = 0.0;
    size_t objectCount = 0;
    size_t triggerCount = 0;
    double songOffset = 0.0;
    bool   dualStart = false;
    uint8_t startMode = 0;
    uint8_t startSpeed = 1;
    bool   startGravity = false;
    bool   startMini = false;
};

class World {
public:
    WorldHeader header;
    std::vector<ObjectDef> objects;
    std::vector<TriggerDef> triggers;

    // Spatial broad-phase grid: cells are 100 units wide in X, 100 tall in Y.
    static constexpr double kCellSize = 100.0;

    void buildSpatialIndex();

    // Query all objects whose AABB may intersect the query box.
    void queryBroadphase(const Aabb& box, SmallVec<uint32_t, 64>& out) const;

    // Query for a point-based activation (orbs/pads/portals/triggers).
    void queryPoint(const Vec2& p, double radius, SmallVec<uint32_t, 32>& out) const;

    // Group members (group id -> object indices), built once.
    void buildGroupIndex();
    [[nodiscard]] const std::vector<uint32_t>* groupMembers(int32_t group) const;

    // Clear object runtime transforms to the authored state.
    void resetRuntime();

private:
    // Z-order style cell key (cx, cy limited to +-2^20 sections, GD max length).
    static int64_t cellKey(int64_t cx, int64_t cy) noexcept {
        return ((cx + (1 << 20)) << 32) | ((cy + (1 << 20)) & 0xFFFFFFFFll);
    }

    FlatMap<int64_t, std::vector<uint32_t>> cells_;
    FlatMap<int32_t, std::vector<uint32_t>> groups_;
};

// Per-object mutable transform state produced by move/rotate/scale/follow
// triggers (mirrors m_objectRect / GroupCommandObject2 results).
struct ObjectRuntime {
    Vec2   offset{};
    double rotation = 0.0;
    double scaleX = 1.0, scaleY = 1.0;
    double alpha = 1.0;
    bool   toggled = true;   // visible/collidable via player-control toggles
    bool   collidable = true;
};

// The complete mutable simulation state. Fully copyable for search.
struct Game {
    const World* world = nullptr;

    Player p1;
    Player p2;

    EffectState effects;
    std::vector<ObjectRuntime> runtime;

    uint64_t tick = 0;
    uint64_t rngSeed = 1;

    bool completed = false;
    bool dead = false;
    uint64_t deathTick = 0;
    uint32_t deathObject = UINT32_MAX;

    uint8_t prevButtons = 0;     // 2-bit: bit0 = P1 held, bit1 = P2 held
    bool    dualActive = false;

    // Camera state (camera.cpp)
    double cameraX = 0.0, cameraY = 0.0, cameraZoom = 1.0;
    double cameraStaticX = 0.0, cameraStaticY = 0.0, cameraStaticZoom = 1.0;

    // End trigger fired?
    bool endTriggerFired = false;

    // Step timing scale: 240/tps. 1.0 is a stock 240 Hz step; a 6000 TPS
    // replay uses 240/6000 = 0.04 so every step advances exactly 1/6000 s.
    // Reset by Game::reset() to 1.0; set by the replay/search/engine paths.
    double stepScale = 1.0;

    [[nodiscard]] double stepSeconds() const noexcept {
        return kPhysicsStepDt * stepScale;
    }

    [[nodiscard]] double timeWarp() const noexcept { return effects.timeWarp; }

    // Initialise to the level start state.
    void reset(const World& w);

    // Final world-space AABB of an object including runtime transform.
    [[nodiscard]] Aabb finalAabb(uint32_t idx) const;
    [[nodiscard]] Vec2 finalCenter(uint32_t idx) const;
    [[nodiscard]] const ObjectRuntime& rt(uint32_t idx) const { return runtime[idx]; }
    [[nodiscard]] ObjectRuntime& rt(uint32_t idx) { return runtime[idx]; }
};

// ---------------------------------------------------------------------------
// One fixed 240Hz physics step (step.cpp).
//   order: trigger pre-work -> edge button dispatch -> timers -> move/area
//          actions -> collision blocks -> player physics + collision
//          -> trigger end-of-tick -> camera -> completion check
// Returns false if either player died this tick.
// ---------------------------------------------------------------------------
bool stepTick(Game& g, uint8_t buttons);

// Sub-step step for CBF modeling (cbf_model.cpp): the dt=0.25 step is split
// at alpha in (0,1) with prevButtons before the edge and nextButtons after.
void stepTickSubstep(Game& g, uint8_t prevButtons, uint8_t nextButtons, double alpha);

// ---------------------------------------------------------------------------
// Collision API (collision.cpp / collision2.cpp / slopes.cpp)
// ---------------------------------------------------------------------------
struct CollideResult {
    bool died = false;
    bool landed = false;         // grounded on a solid surface this tick
    bool crushed = false;
    uint32_t deathObject = UINT32_MAX;
    double supportY = 0.0;       // surface Y under the player (GD units)
    double supportSlope = 0.0;   // slope rise/run at the contact (0 for flat)
};

// Full collision pass for one player: solids/slopes/ceilings + hazards +
// triggerable object activation. Mutates player position/velocity.
CollideResult collidePlayer(Game& g, Player& pl);

// Ground probe used by gravity modes.
bool groundCheck(const Game& g, const Player& pl, double& supportYOut);

// Slope support: given a player AABB and slope object, returns true + surface Y.
bool slopeSupport(const Game& g, const ObjectDef& o, double px, double halfW,
                  double& surfaceY, double& slopeOut);

// Player rotation visuals (rotation.cpp)
void updateRotation(Player& pl, double dt);

// Camera update (camera.cpp)
void updateCamera(Game& g, double dt);

// Orb / pad / portal activation helpers (collision2.cpp)
void activateObject(Game& g, Player& pl, uint32_t objIndex);
void checkPointActivations(Game& g, Player& pl, bool pressedThisTick);

} // namespace sim
