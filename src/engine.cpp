#include "engine.hpp"
#include "world_export.hpp"
#include "player_state.hpp"
#include "settings.hpp"
#include "sim/search.hpp"
#include "offsets.hpp"

#include <algorithm>
#include <cmath>

namespace fwa {

Engine& Engine::get() {
    static Engine e;
    return e;
}

Engine::~Engine() {
    stopLivePathfinder();
    detach();
}

void Engine::attach(PlayLayer* layer) {
    std::lock_guard lock(mutex_);
    layer_ = layer;
    if (layer_) rebuildWorld();
}

void Engine::detach() {
    std::lock_guard lock(mutex_);
    layer_ = nullptr;
    playing_ = false;
    copilot_ = false;
}

void Engine::rebuildWorld() {
    world_ = exportWorldFromPlayLayer(layer_);
    mirror_ = {};
    mirror_.reset(world_);
}

void Engine::onLevelReset() {
    std::lock_guard lock(mutex_);
    if (layer_) rebuildWorld();
    playTick_ = 0;
}

void Engine::onLevelComplete() {
    stopMacro();
}

void Engine::onPlayerDeath() {
    const Settings& s = Settings::get();
    if (s.autoReset() && playing_) {
        playTick_ = 0;
    }
}

void Engine::onButton(bool down, int button, bool isPlayer1) {
    (void)button;
    uint8_t bits = held_.load();
    const uint8_t mask = isPlayer1 ? buttons::kPlayer1 : buttons::kPlayer2;
    if (down) bits = static_cast<uint8_t>(bits | mask);
    else      bits = static_cast<uint8_t>(bits & ~mask);
    held_.store(bits);
}

double Engine::activeTps() const {
    // Playback rate: the macro's own rate when TPS bypass is on, otherwise the
    // stock 240 Hz step the game already took this frame.
    if (!tpsOverride_.load()) return sim::tps::kNativeTps;
    const double tps = tps_.load();
    return sim::tps::isValidTps(tps) ? tps : sim::tps::kNativeTps;
}

double Engine::macroTps() const {
    std::lock_guard lock(const_cast<std::mutex&>(mutex_));
    return sim::tps::clampTps(macro_.macroTps);
}

uint32_t Engine::stepsForFrame() const {
    // How many physics steps of `activeTps` fit inside one native 240 Hz frame.
    // 6000 TPS => 25 steps; 1000 TPS => 4.1667, kept fractional through the
    // accumulator so the average is exact. Clamped so a pathological rate can
    // never stall the render thread.
    const double steps = activeTps() / sim::tps::kNativeTps;
    const uint32_t maxSteps = std::max<uint32_t>(1, maxStepsPerFrame_.load());
    const uint32_t whole = static_cast<uint32_t>(std::floor(steps));
    return std::clamp<uint32_t>(whole, 1, maxSteps);
}

void Engine::setTpsOverride(bool enabled, double tps) {
    tpsOverride_.store(enabled);
    tps_.store(sim::tps::clampTps(tps));
    if (enabled) {
        // The bypass replays at the override rate, so the mirror steps with the
        // matching delta scale.
        std::lock_guard lock(mutex_);
        mirror_.stepScale = sim::tps::stepScaleFor(sim::tps::clampTps(tps));
    } else {
        std::lock_guard lock(mutex_);
        mirror_.stepScale = 1.0;
    }
}

void Engine::stepMirrorN(uint32_t steps) {
    for (uint32_t i = 0; i < steps; ++i) {
        if (mirror_.dead || mirror_.completed) break;
        sim::stepTick(mirror_, held_.load());
    }
}

void Engine::onGameTick(uint8_t buttons) {
    std::lock_guard lock(mutex_);
    if (!layer_) return;

    if (playing_) {
        // One native frame advances `stepsPerFrame` macro ticks when the TPS
        // bypass is on, so a 6000 TPS macro plays 25 ticks per frame and keeps
        // its real-time length. The fractional accumulator makes non-multiples
        // (e.g. 1000 TPS) average out exactly instead of drifting.
        uint32_t advance = 1;
        if (tpsOverride_.load()) {
            advance = playAccumulator_.advance(activeTps(), maxStepsPerFrame_.load());
        }

        const std::vector<uint8_t> ticks = macro_.toTickButtons(0);
        for (uint32_t i = 0; i < advance; ++i) {
            const uint64_t tick = playTick_.load();
            if (tick >= ticks.size()) { stopMacro(); return; }
            const uint8_t want = ticks[tick];

            // Feed the live layer the macro's button state (edge detection
            // happens inside GJBaseGameLayer through the normal pushButton path).
            if (want & 1u) {
                layer_->handleButton(true, 1, !(buttons & 1u));
            }
            if (want & 2u) {
                layer_->handleButton(true, 2, !(buttons & 2u));
            }
            playTick_.store(tick + 1);
        }
        return;
    }

    // Mirror step for the deterministic state (used by the overlay and the
    // copilot). The mirror never influences the real run unless playback is on.
    // With the TPS bypass active we run `stepsForFrame` scaled steps instead of
    // one native step so the mirror tracks the accelerated replay.
    if (tpsOverride_.load()) {
        // Fractional accumulator: at 1000 TPS the engine runs 4 steps on most
        // frames and a 5th every 6th frame, averaging exactly 1000 steps/s.
        const uint32_t whole = stepAccumulator_.advance(
            activeTps(), std::max<uint32_t>(1, maxStepsPerFrame_.load()));
        sim::stepTick(mirror_, buttons);
        for (uint32_t i = 1; i < whole; ++i) {
            if (mirror_.dead || mirror_.completed) break;
            sim::stepTick(mirror_, buttons);
        }
        return;
    }

    sim::stepTick(mirror_, buttons);
}

void Engine::loadMacro(sim::MacroSequence macro) {
    std::lock_guard lock(mutex_);
    macro_ = std::move(macro);
    playTick_ = 0;
    macroStep_ = 0;
    stepAccumulator_.reset();
    playAccumulator_.reset();
    // A macro tagged at a non-native rate drives the override automatically so
    // an in-memory 6000 TPS solution replays at 6000 TPS.
    if (!sim::tps::isValidTps(macro_.macroTps) ||
        std::abs(macro_.macroTps - sim::tps::kNativeTps) > 1e-6) {
        mirror_.stepScale = sim::tps::stepScaleFor(macro_.macroTps);
    }
}

void Engine::playMacro() {
    if (macro_.events.empty()) return;
    playing_ = true;
}

void Engine::stopMacro() {
    playing_ = false;
    playAccumulator_.reset();
}

bool Engine::safeModeActive() const {
    return Settings::get().safeMode() || safeOverride_.load();
}

void Engine::setSafeModeOverride(bool on) {
    safeOverride_.store(on);
}

void Engine::startLivePathfinder() {
    if (copilot_.exchange(true)) return;

    // A finished run clears copilot_ but leaves worker_ joinable;
    // assigning a new std::thread to a joinable one calls terminate().
    if (worker_.joinable()) worker_.join();
    stopWorker_ = false;

    // Snapshot the world by value under the mutex. The worker must never
    // read world_ directly: attach()/onLevelReset() rebuild it on the main
    // thread while a search is running. F2 before a PlayLayer exists (or
    // after quitting) has no world to search at all.
    sim::World world;
    {
        std::lock_guard lock(mutex_);
        if (!layer_) { copilot_ = false; return; }
        world = world_;
    }
    bool hasGameplayObject = false;
    for (const sim::ObjectDef& o : world.objects) {
        if (o.kind != sim::ObjectKind::Decoration) { hasGameplayObject = true; break; }
    }
    if (!hasGameplayObject) { copilot_ = false; return; }

    worker_ = std::thread([this, world = std::move(world)]() mutable {
        sim::SearchOptions opts;
        opts.beamWidth = static_cast<uint32_t>(Settings::get().beamWidth());
        opts.maxTicks = 240u * 60u * 5u;
        opts.threads = static_cast<uint32_t>(Settings::get().threadCount());

        while (!stopWorker_.load() && copilot_.load()) {
            sim::SearchResult res = sim::searchPath(world, opts);
            if (!res.ok) break;
            loadMacro(std::move(res.macro));
            playMacro();
            break;
        }
        copilot_ = false;
    });
}

void Engine::stopLivePathfinder() {
    stopWorker_ = true;
    if (worker_.joinable()) worker_.join();
    copilot_ = false;
}

void Engine::resyncMirror() {
    if (!layer_ || !layer_->m_player1) return;
    sim::PlayerState live = capturePlayerState(layer_->m_player1);
    mirror_.p1.s = live;
    mirror_.tick = playTick_.load();
}

} // namespace fwa
