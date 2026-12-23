#pragma once

// Background job manager ("sim planner"): runs macro loading + window counting
// + dependent pair search + pathfinding off the render thread and publishes
// results to the overlay.

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "sim/window_counter.hpp"
#include "sim/nan_precision.hpp"
#include "sim/macro_ir.hpp"
#include "sim/search.hpp"
#include "vulkan/vk_turbo_search.hpp"

namespace fwa {

enum class PlannerStage {
    Idle,
    LoadingMacro,
    CountingWindows,
    SearchingPairs,
    SolvingLevel,
    Finished,
    Failed
};

class SimPlanner {
public:
    static SimPlanner& get();

    // Job 1: count windows (+ optional dependent pairs / Vulkan turbo).
    // The count runs in the macro's own tick domain unless `quantizeTo240`.
    void startCount(const sim::World& world, sim::MacroSequence macro,
                    bool withPairs, bool useVulkan, bool quantizeTo240 = false);

    // Job 2: autonomous solve, then auto-count the produced macro.
    // `searchTps` is the rate the search (and its emitted macro) runs at.
    void startSolve(const sim::World& world, double searchTps = 240.0);

    // Job 3: broken-macro repair from a death tick.
    void startRepair(const sim::World& world, sim::MacroSequence broken,
                     uint64_t fromTick);

    void cancel();

    [[nodiscard]] PlannerStage stage() const { return stage_.load(); }
    [[nodiscard]] double progress() const { return progress_.load(); }
    [[nodiscard]] std::string statusLine() const;

    // Result access (safe from any thread).
    [[nodiscard]] const sim::WindowCountReport* lastReport() const;
    [[nodiscard]] const sim::MacroSequence* lastMacro() const;
    [[nodiscard]] const sim::NanPrecisionResult* lastNanPrecision() const;

    // ---- Pathfinder handoff -------------------------------------------
    // The most recent in-memory pathfinder solution, normalized to 240 Hz and
    // optionally centered with robustifyPlan(). The macro never touches disk
    // unless the user exports it: promoting it makes it the active macro for
    // counting / F5 playback / hitborders projection / video rendering.
    [[nodiscard]] bool hasPathfindedMacro() const;
    [[nodiscard]] std::optional<sim::MacroSequence> latestPathfindedMacro() const;

    // Promote the in-memory solve to the active macro. Returns the promoted
    // macro (or nullopt if there is none). Fires the onPromoted callback on the
    // calling thread.
    std::optional<sim::MacroSequence> usePathfindedMacro();
    void clearPathfindedMacro();
    // Replace the in-memory solve / the last published macro (used by the TPS
    // page after rescaling or reinterpreting a macro).
    void setPathfindedMacro(const sim::MacroSequence& macro);
    void setLastMacro(const sim::MacroSequence& macro);

    // Badge text for the HUD / menu: "[Pathfinded Solution - N inputs]".
    [[nodiscard]] std::string pathfindedBadge() const;
    // Short description of the active macro source for the render page.
    [[nodiscard]] std::string activeMacroSourceLabel() const { return activeSource_; }
    void setActiveMacroSource(std::string label);

    // Number of inputs in the in-memory solve (0 when none).
    [[nodiscard]] size_t pathfindedInputCount() const;

    void setOnPathfindedPromoted(std::function<void(const sim::MacroSequence&)> cb);

    // Completion callbacks invoked on the main thread via
    // geode::queueInMainThread. Multiple subscribers are supported (the
    // overlay and the menu both refresh on finish); remove a subscription
    // when its owner dies so the callback never fires on a dangling `this`.
    struct OnFinishedSubscription {
        std::function<void()> cb;
    };
    using OnFinishedHandle = std::shared_ptr<OnFinishedSubscription>;
    OnFinishedHandle addOnFinished(std::function<void()> cb);
    void removeOnFinished(OnFinishedHandle handle);

private:
    SimPlanner() = default;
    ~SimPlanner();

    void joinWorker();
    [[nodiscard]] std::string pathfindedBadgeLocked() const;
    void publish(std::unique_ptr<sim::WindowCountReport> report,
                 std::unique_ptr<sim::MacroSequence> macro, PlannerStage st,
                 const std::string& line);

    std::thread worker_;
    // GPU prefilter for counts (counts run on the single worker thread, so
    // this is never used concurrently).
    fwa::vk::TurboSweepService gpuService_;
    std::atomic<bool> cancel_{false};
    std::atomic<PlannerStage> stage_{PlannerStage::Idle};
    std::atomic<double> progress_{0.0};

    mutable std::mutex stateMutex_;
    std::string statusLine_ = "idle";
    std::unique_ptr<sim::WindowCountReport> report_;
    std::unique_ptr<sim::MacroSequence> macro_;
    std::unique_ptr<sim::NanPrecisionResult> nan_;
    std::vector<OnFinishedHandle> onFinishedCbs_;

    // Pathfinder handoff state (guarded by stateMutex_).
    std::optional<sim::MacroSequence> latestPathfindedMacro_;
    std::optional<sim::MacroSequence> activeMacro_;
    std::function<void(const sim::MacroSequence&)> onPromoted_;
    std::string activeSource_ = "none";
};

} // namespace fwa
