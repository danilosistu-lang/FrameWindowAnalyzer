#pragma once

// The in-game tick engine: mirrors the real PlayLayer state into a sim::Game,
// replays macros through the deterministic simulator, drives macro playback on
// the live layer, and keeps the mirror in resync.

#include <Geode/Geode.hpp>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>

#include "sim/world.hpp"
#include "sim/macro_ir.hpp"
#include "sim/cbf_model.hpp"

namespace fwa {

class Engine {
public:
    static Engine& get();

    // Lifecycle tied to PlayLayer.
    void attach(PlayLayer* layer);
    void detach();

    [[nodiscard]] bool attached() const { return layer_ != nullptr; }
    [[nodiscard]] sim::World& world() { return world_; }
    [[nodiscard]] PlayLayer* layer() const { return layer_; }

    // Called from the GJBaseGameLayer::handleButton hook per native button edge.
    void onButton(bool down, int button, bool isPlayer1);

    // Held 2-bit state observed this tick (bit0 = P1, bit1 = P2).
    [[nodiscard]] uint8_t heldButtons() const noexcept { return held_.load(); }

    // Called from the GJBaseGameLayer::update hook (post-original).
    void onGameTick(uint8_t buttons);
    void onLevelReset();
    void onLevelComplete();
    void onPlayerDeath();

    // Macro playback: when active, the mod overrides the native button state.
    void loadMacro(sim::MacroSequence macro);
    void playMacro();
    void stopMacro();
    [[nodiscard]] bool isPlaying() const { return playing_.load(); }
    [[nodiscard]] uint64_t playbackTick() const { return playTick_.load(); }

    // ---- Built-in TPS bypass -------------------------------------------
    // Replay at an arbitrary rate by running `activeTps / 240` physics steps per
    // frame (each step scaled to 1/activeTps seconds), instead of one stock
    // 240 Hz step. `maxStepsPerFrame` keeps the live frame pacing responsive
    // when the override is very high.
    void setTpsOverride(bool enabled, double tps);
    [[nodiscard]] bool tpsOverrideEnabled() const { return tpsOverride_.load(); }
    [[nodiscard]] double activeTps() const;
    // Steps to run for this frame at the active rate (clamped).
    [[nodiscard]] uint32_t stepsForFrame() const;
    [[nodiscard]] double macroTps() const;

    // Advance `steps` physics steps of the mirror at the active rate.
    void stepMirrorN(uint32_t steps);

    // Safe mode isolates stats while the bot touches an attempt: with no
    // stats API to hook in this codebase, that means macro playback runs
    // only in the mirror (never injecting buttons into the live layer)
    // and the TPS physics override is refused. Turn it off to allow live
    // injection.
    [[nodiscard]] bool safeModeActive() const;
    void setSafeModeOverride(bool on);

    // Live co-pilot: searches one decision at a time. Returns false when
    // there is no level to search (no PlayLayer or no gameplay objects).
    bool startLivePathfinder();
    void stopLivePathfinder();

private:
    Engine() = default;
    ~Engine();

    void rebuildWorld();
    void resyncMirror();
    // Stop playback and release any injected buttons. Assumes mutex_ held.
    void stopMacroLocked();

    PlayLayer* layer_ = nullptr;
    sim::World world_;
    sim::Game mirror_;
    sim::MacroSequence macro_;
    // Cached held-state stream for playback, built once in loadMacro()
    // (rebuilding it every frame made onGameTick allocate on the hot path).
    std::vector<uint8_t> macroTicks_;
    // Held state last injected into the live layer during playback. Edges
    // are diffed against this so presses and releases are each injected
    // exactly once, instead of re-pressing every tick and never releasing.
    std::atomic<uint8_t> injectedButtons_{0};

    std::atomic<uint8_t> held_{0};
    std::atomic<bool> playing_{false};
    std::atomic<bool> copilot_{false};
    std::atomic<uint64_t> playTick_{0};
    std::atomic<uint64_t> macroStep_{0};     // step index at the macro's own rate
    std::atomic<bool> safeOverride_{false};
    std::atomic<bool> tpsOverride_{false};
    std::atomic<double> tps_{6000.0};
    std::atomic<uint32_t> maxStepsPerFrame_{64};
    // Fractional step accumulators at rates that are not a multiple of 240:
    // one for macro playback (ticks per frame), one for the mirror.
    sim::tps::StepAccumulator playAccumulator_;
    sim::tps::StepAccumulator stepAccumulator_;
    std::mutex mutex_;

    std::thread worker_;
    std::atomic<bool> stopWorker_{false};
};

} // namespace fwa
