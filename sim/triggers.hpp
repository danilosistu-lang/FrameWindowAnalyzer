#pragma once

// GJEffectManager model: counters, item state, timers, activate/stop commands,
// spawn queues, and the FNV1a trigger-state hash used for search memoization.

#include <cstdint>
#include <vector>
#include <string>

#include "sim/gd.hpp"
#include "sim/object_ids.hpp"
#include "sim/containers.hpp"

namespace sim {

class World;
struct Game;

// A live move/rotate/scale/follow command (GroupCommandObject2 equivalent).
struct MoveCommand {
    uint32_t ownerTrigger = 0xFFFFFFFFu;  // TriggerDef index
    int32_t  targetGroup = 0;
    double   elapsed = 0.0;
    double   duration = 0.0;
    double   fromOffsetX = 0.0, fromOffsetY = 0.0;
    double   toOffsetX = 0.0, toOffsetY = 0.0;
    double   fromRotation = 0.0, toRotation = 0.0;
    double   fromScaleX = 1.0, fromScaleY = 1.0;
    double   toScaleX = 1.0, toScaleY = 1.0;
    double   fromAlpha = 1.0, toAlpha = 1.0;
    int32_t  easing = 0;
    bool     follow = false;
    bool     followPlayer1 = true;
    double   followSpeed = 1.0;
    double   maxSpeed = 0.0;
    double   followDelay = 0.0;
    double   followDelayTimer = 0.0;
    bool     active = true;
};

// A delayed spawn (spawn trigger).
struct SpawnEntry {
    uint32_t triggerIndex = 0xFFFFFFFFu;
    double   delay = 0.0;
    double   remaining = 0.0;
    bool     player2 = false;
};

// All mutable trigger/counter/gameplay-effect state. Copied per search node.
struct EffectState {
    FlatMap<int32_t, double> items;

    std::vector<MoveCommand> commands;
    std::vector<SpawnEntry>  spawns;

    double timeWarp = 1.0;
    Lcg    rng{1u};

    mutable uint64_t stateHash = kFnvOffset;
    mutable bool     hashValid = false;

    void invalidateHash() noexcept { hashValid = false; }

    [[nodiscard]] uint64_t computeHash() const;

    [[nodiscard]] double getItem(int32_t id, double fallback = 0.0) const;
    void setItem(int32_t id, double v);
    void addItem(int32_t id, double delta);

    void addCommand(MoveCommand cmd);
    void removeCommandsForGroup(int32_t group, bool pause);
    void resumeCommandsForGroup(int32_t group);

    void stepSpawns(double dt);

    void reset();
};

// ---------------------------------------------------------------------------
// Easing
// ---------------------------------------------------------------------------
double easeValue(int32_t easing, double t);
double easeBack(int32_t kind, double t);

// ---------------------------------------------------------------------------
// Command stepping (triggers_move.cpp)
// ---------------------------------------------------------------------------
void stepMoveCommands(Game& g, double dt);
void stepFollowCommands(Game& g, double dt);

// ---------------------------------------------------------------------------
// Trigger fires (each implemented in its own triggers_*.cpp file)
// ---------------------------------------------------------------------------
void fireMove(Game& g, const TriggerDef& t);
void fireRotate(Game& g, const TriggerDef& t);
void fireScale(Game& g, const TriggerDef& t);
void fireAlpha(Game& g, const TriggerDef& t);

void fireFollow(Game& g, const TriggerDef& t, bool playerFollow);

void fireToggle(Game& g, const TriggerDef& t);
void fireSpawn(Game& g, const TriggerDef& t);
void fireStop(Game& g, const TriggerDef& t);
void firePause(Game& g, const TriggerDef& t);
void fireResume(Game& g, const TriggerDef& t);
void fireToggleGroup(Game& g, int32_t group, bool activate);

void fireCount(Game& g, const TriggerDef& t, bool instant);
void firePickup(Game& g, const TriggerDef& t);
void fireItemEdit(Game& g, const TriggerDef& t);
void afterCountChange(Game& g, const TriggerDef& t, bool instant);
bool itemComparePasses(const EffectState& fx, const TriggerDef& t);

void fireCollision(Game& g, const TriggerDef& t);
void fireTouch(Game& g, const TriggerDef& t);

void fireArea(Game& g, const TriggerDef& t, double dt);

void fireCamera(Game& g, const TriggerDef& t);
void fireTimeWarp(Game& g, const TriggerDef& t);
bool executeRandomTrigger(Game& g, const TriggerDef& t);
void executeEndTrigger(Game& g);

// Central dispatcher (triggers_fire.cpp): executes one trigger's effect.
void fireTrigger(Game& g, const TriggerDef& t);

// Level load-time analysis (triggers_analyze.cpp).
void analyzeTriggerGraph(World& w);
bool isMenuGroup(const World& w, int32_t group);

} // namespace sim
