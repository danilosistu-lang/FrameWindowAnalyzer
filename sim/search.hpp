#pragma once

// APT-style autonomous pathfinder: multi-threaded beam search over quantized
// game states with diversity-preserving pruning, failure learning, missed
// portal debt recovery, and item/counter goal inference.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sim/macro_ir.hpp"
#include "sim/world.hpp"

namespace sim {

struct SearchOptions {
    uint32_t beamWidth = 150;
    uint32_t maxTicks = 240ull * 60ull * 10ull;   // 10 minutes of *native* time
    uint32_t threads = 0;                          // 0 = hardware concurrency
    uint32_t checkpointInterval = 120;             // ticks between checkpoints
    bool     enableDebtRecovery = true;
    bool     enableBackoff = true;
    uint32_t maxRestarts = 8;
    uint32_t killZoneRadius = 6;

    // Goal inference for item/counter trigger chains.
    bool     inferItemGoals = true;

    // ---- Search rate ----------------------------------------------------
    // Physics steps per second the search (and the macro it emits) runs at.
    // 240 = stock. Higher rates give the solver finer input granularity at the
    // same real-time resolution; every tick-domain constant below is scaled by
    // `targetTps / 240` so real-time windows stay identical.
    double   targetTps = 240.0;

    // ---- Tick-domain tuning (all expressed at 240 Hz, scaled internally) ---
    // Minimum number of *real-time* milliseconds a press or a release is held;
    // prevents the solver from burning beam slots on single-tick flutter at
    // high TPS. Scaled to ticks by `minHoldMs * targetTps / 1000`.
    double   minHoldMs = 4.0;
    // Extra cost applied to a node that toggles a button relative to its
    // parent, expressed in world units at 240 TPS. Zero means the score is
    // pure progress, exactly like a stock solve. Above 240 the *effective*
    // per-toggle cost grows with targetTps/240 so a 6000 TPS search is not
    // seduced by 25x more single-step flutter opportunities.
    double   pressCost = 0.0;
    // Real-time decision-zone length / lead window, in milliseconds. The beam
    // commits an action and holds it for at least this long at any TPS.
    double   commitWindowMs = 8.0;

    // Scaled helpers used by the search internals.
    [[nodiscard]] double tpsScale() const noexcept;
    [[nodiscard]] uint32_t minHoldTicks() const noexcept;
    [[nodiscard]] uint32_t commitWindowTicks() const noexcept;
    [[nodiscard]] double scaledPressCost() const noexcept;
    // Convert a native (240 Hz) tick budget into steps at targetTps.
    [[nodiscard]] uint32_t scaledMaxTicks() const noexcept {
        return static_cast<uint32_t>(std::max(
            1.0, std::round(static_cast<double>(maxTicks) * tpsScale())));
    }

    // Debug / progress.
    std::function<void(uint32_t layer, size_t beamSize, double progress)> onLayer;
};

struct SearchResult {
    bool ok = false;
    std::string message;
    MacroSequence macro;         // solved macro (or repaired continuation), tps-tagged
    uint64_t ticksSearched = 0;
    uint32_t layersExpanded = 0;
    uint32_t restarts = 0;
    double elapsedMs = 0.0;

    // Filled when the solver had to repair a broken input sequence.
    bool repaired = false;
    uint64_t repairFromTick = 0;
};

// Offline full-level solve from the world start.
SearchResult searchPath(const World& world, const SearchOptions& opts = {});

// Broken-macro repair: continues an existing macro from a given tick using the
// search engine, splicing the continuation into the macro.
SearchResult repairMacro(const World& world, const MacroSequence& broken,
                         uint64_t fromTick,
                         const SearchOptions& opts = {});

// Live co-pilot: steps the game one tick at a time, yielding the recommended
// button each tick. Returns false when the plan is exhausted.
bool liveCopilotStep(const World& world, Game& g, const SearchOptions& opts,
                     uint8_t& outButtons);

} // namespace sim
