#pragma once

// Internal search machinery shared by the search*.cpp translation units.

#include <algorithm>
#include <atomic>
#include <memory>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "sim/search.hpp"
#include "sim/containers.hpp"
#include "sim/triggers.hpp"

namespace sim::search_internal {

// A quantized deduplication key: (round(x), floor(y/2), floor(yVel/0.5), mode,
// onGround, gravity, mini, jumpBuffered, dash, triggerHash).
struct StateKey {
    uint64_t tick = 0;   // depth: only states at the same depth can collide
    int32_t  x = 0;      // round(player x)
    int32_t  y = 0;      // floor(y / 2)
    int32_t  vy = 0;     // floor(vy / 0.5)
    uint8_t  mode = 0;
    uint8_t  flags = 0;  // bit0 onGround, bit1 gravity, bit2 mini, bit3 buffered, bit4 dash
    uint64_t triggerHash = 0;

    bool operator==(const StateKey& o) const noexcept {
        return tick == o.tick && x == o.x && y == o.y && vy == o.vy && mode == o.mode &&
               flags == o.flags && triggerHash == o.triggerHash;
    }
};

struct StateKeyHash {
    size_t operator()(const StateKey& k) const noexcept {
        uint64_t h = k.tick;
        h = h * 1000003ull ^ static_cast<uint32_t>(k.x);
        h = h * 1000003ull ^ static_cast<uint32_t>(k.y);
        h = h * 1000003ull ^ static_cast<uint32_t>(k.vy);
        h = h * 1000003ull ^ k.mode;
        h = h * 1000003ull ^ k.flags;
        h = h * 1000003ull ^ k.triggerHash;
        return static_cast<size_t>(h);
    }
};

StateKey quantize(const Game& g);

// Immutable persistent action chain: O(1) copy-on-expand, no per-node plan
// vectors. Walking `prev` recovers the full button history.
struct ActionChain {
    uint8_t  action = 0;
    uint32_t length = 0;
    std::shared_ptr<const ActionChain> prev;
};

// One beam node.
struct BeamNode {
    Game     game;
    std::shared_ptr<const ActionChain> chain;
    uint16_t tickInLayer = 0;    // hold count inside the decision zone
    uint8_t  action = 0;         // buttons taken from the parent state
    float    score = 0.0f;
    uint32_t depth = 0;
    // TPS support: how many consecutive steps the *current* action has run.
    // `lastChangeRun` is the length of the most recent completed run, which is
    // what the minimum-hold guard checks: a run may only be broken once it has
    // lasted at least `minHoldTicks`. This suppresses single-step flutter at
    // 6000 TPS without ever making a release unreachable (a release is a
    // change, and a change is only blocked while the run is still too short).
    uint32_t holdRun = 0;
    uint32_t lastChangeRun = 0;
};

// Kill zone memory: [xFrom, xTo] x [yFrom, yTo] rectangles where the player
// always dies.
struct KillZone {
    int32_t xFrom = 0, xTo = 0;
    int32_t yFrom = 0, yTo = 0;
    uint32_t hits = 0;
};

// Shared search context.
struct Context {
    const World* world = nullptr;
    const SearchOptions* opts = nullptr;

    std::vector<BeamNode> beam;
    std::vector<BeamNode> children;

    std::unordered_set<StateKey, StateKeyHash> seen;
    std::vector<KillZone> killZones;

    // Portal debt: ticks where a speed/mode portal was missed.
    std::vector<uint64_t> debtTicks;

    // Item/counter goals discovered by inference.
    FlatMap<int32_t, double> itemGoals;

    // Historical layer stores are owned here so a finished search can be
    // reconstructed into a macro.
    std::vector<std::vector<BeamNode>> layers;

    // Statistics
    std::atomic<uint64_t> expandedTicks{0};
    std::mutex statsMutex;
};

// search_layer.cpp : diversity-preserving beam pruning.
void pruneBeam(Context& ctx, std::vector<BeamNode>& candidates, uint32_t beamWidth);

// search_expand.cpp : expand the beam one tick with up to 2 actions/player.
void expandBeam(Context& ctx, std::vector<BeamNode>& out);

// search_backoff.cpp : failure learning.
void recordKillZone(Context& ctx, const Game& deathState, uint32_t radius);
bool isKillZone(const Context& ctx, double x, double y);
uint32_t adaptiveBeamWidth(const Context& ctx);

// search_debt.cpp : missed portal detection.
void detectPortalDebt(Context& ctx, const Game& g);

// search_causes.cpp : item/counter goal inference from triggers.
void inferItemGoals(Context& ctx);

// search_costs.cpp : node scoring.
float scoreNode(const Context& ctx, const Game& g, uint32_t depth);

// search_maps.cpp : quantized memoization map operations.
bool tryInsertSeen(Context& ctx, const Game& g);
void clearSeen(Context& ctx);

// search_restart.cpp : decision-zone prefix holding + restart management.
bool shouldRestart(const Context& ctx, uint32_t tick);
std::vector<uint8_t> extractPlan(const Context& ctx, uint32_t finalNodeIndex);

// Reconstruct a macro from a completed plan.
MacroSequence planToMacro(const Context& ctx, const std::vector<uint8_t>& plan,
                          uint64_t startTick);

} // namespace sim::search_internal
