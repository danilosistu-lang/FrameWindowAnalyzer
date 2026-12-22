#pragma once

// Click Between Frames (CBF) sub-step model.
//
// The vanilla game consumes 240 input samples per second (one per physics
// tick). CBF-style frame capture can inject the edge at an arbitrary point
// alpha in [0, 1) inside a tick. This model reproduces that: the 0.25-unit
// step is split into a pre-edge integration holding the previous button state
// and a post-edge integration holding the new state, with the exact edge
// transition applied at the split point.

#include <cstdint>
#include <functional>
#include <vector>

#include "sim/macro_ir.hpp"
#include "sim/world.hpp"

namespace sim {

inline constexpr uint64_t kSnapshotInterval = 32;

// A recorded baseline trajectory sample at a tick.
struct TrajectorySample {
    uint64_t tick = 0;
    double x = 0.0, y = 0.0, vy = 0.0;
    uint8_t mode = 0;
    bool onGround = false;
    bool alive = true;
};

// Periodic snapshot of full Game state for fast window perturbation.
struct GameSnapshot {
    uint64_t tick = 0;
    Game game;
};

// How a replay maps the macro's steps onto simulated physics steps.
enum class ReplayTpsMode : uint8_t {
    MacroNative = 0,  // replay one physics step per macro step at macro.macroTps
    Force240,         // quantize the macro to 240 Hz, replay at stock rate
    ForceTps          // replay at ReplayOptions::replayTps regardless of macro
};

struct ReplayOptions {
    bool recordSnapshots = true;
    bool recordTrajectory = true;
    uint32_t snapshotInterval = static_cast<uint32_t>(kSnapshotInterval);

    // TPS handling (see ReplayTpsMode).
    ReplayTpsMode tpsMode = ReplayTpsMode::MacroNative;
    double replayTps = 240.0;   // only used by ForceTps

    // Effective rate + physics step scale for these options + this macro.
    [[nodiscard]] double effectiveTps(const MacroSequence& macro) const noexcept;
};

struct ReplayResult {
    bool completed = false;
    bool died = false;
    uint64_t deathTick = 0;
    uint64_t finalTick = 0;
    double finalX = 0.0, finalY = 0.0;
    std::vector<TrajectorySample> trajectory;
    std::vector<GameSnapshot> snapshots;
};

// Replay the baseline macro (tick-resolution) while recording trajectory and
// periodic snapshots. `maxTicks` of 0 means "run until completion or death".
ReplayResult replayMacro(const World& w, const MacroSequence& macro,
                         const ReplayOptions& opts = {},
                         uint64_t maxTicks = 0);

// Replay a macro with full sub-step fidelity: every event whose subStepOffset
// differs from 0 is injected mid-tick via stepTickSubstep.
ReplayResult replayMacroWithCbf(const World& w, const MacroSequence& macro,
                                const ReplayOptions& opts = {},
                                uint64_t maxTicks = 0);

// Build the per-tick button array for a macro (P1 = bit0, P2 = bit1).
std::vector<uint8_t> buildTickButtons(const MacroSequence& macro, uint64_t ticks);

// Steps one tick using an explicit alpha split. alpha <= 0 or >= 1 falls
// through to the plain tick step.
void stepTickSubstep(Game& g, uint8_t prevButtons, uint8_t nextButtons, double alpha);

// Find the snapshot at or before `tick` (returns nullptr when none).
const GameSnapshot* findSnapshot(const std::vector<GameSnapshot>& snaps, uint64_t tick);

} // namespace sim
