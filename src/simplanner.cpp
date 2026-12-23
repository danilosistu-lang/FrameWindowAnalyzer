#include "simplanner.hpp"
#include "settings.hpp"
#include "sim/robust.hpp"
#include "sim/tps.hpp"

#include <Geode/Geode.hpp>
#include <algorithm>
#include <cstdio>

namespace fwa {

SimPlanner& SimPlanner::get() {
    static SimPlanner p;
    return p;
}

SimPlanner::~SimPlanner() { cancel(); }

void SimPlanner::joinWorker() {
    cancel_ = true;
    if (worker_.joinable()) worker_.join();
    cancel_ = false;
}

void SimPlanner::cancel() {
    cancel_ = true;
    if (worker_.joinable() && worker_.get_id() != std::this_thread::get_id()) {
        worker_.join();
    }
}

std::string SimPlanner::statusLine() const {
    std::lock_guard lock(stateMutex_);
    return statusLine_;
}

const sim::WindowCountReport* SimPlanner::lastReport() const {
    std::lock_guard lock(stateMutex_);
    return report_.get();
}

const sim::MacroSequence* SimPlanner::lastMacro() const {
    std::lock_guard lock(stateMutex_);
    return macro_.get();
}

const sim::NanPrecisionResult* SimPlanner::lastNanPrecision() const {
    std::lock_guard lock(stateMutex_);
    return nan_.get();
}

SimPlanner::OnFinishedHandle SimPlanner::addOnFinished(std::function<void()> cb) {
    auto sub = std::make_shared<OnFinishedSubscription>();
    sub->cb = std::move(cb);
    std::lock_guard lock(stateMutex_);
    onFinishedCbs_.push_back(sub);
    return sub;
}

void SimPlanner::removeOnFinished(OnFinishedHandle handle) {
    if (!handle) return;
    std::lock_guard lock(stateMutex_);
    onFinishedCbs_.erase(
        std::remove(onFinishedCbs_.begin(), onFinishedCbs_.end(), handle),
        onFinishedCbs_.end());
}

void SimPlanner::publish(std::unique_ptr<sim::WindowCountReport> report,
                         std::unique_ptr<sim::MacroSequence> macro,
                         PlannerStage st, const std::string& line) {
    std::vector<OnFinishedHandle> cbs;
    {
        std::lock_guard lock(stateMutex_);
        if (st == PlannerStage::Failed) {
            // A failed job invalidates the previous results; leaving them
            // in place would present a stale report as if it were current.
            report_.reset();
            macro_.reset();
            nan_.reset();
        } else {
            if (report) report_ = std::move(report);
            if (macro) macro_ = std::move(macro);
        }
        statusLine_ = line;
        stage_ = st;
        cbs = onFinishedCbs_;
    }
    for (auto& sub : cbs) {
        if (sub && sub->cb) geode::queueInMainThread(sub->cb);
    }
}

void SimPlanner::startCount(const sim::World& world, sim::MacroSequence macro,
                            bool withPairs, bool useVulkan, bool quantizeTo240) {
    joinWorker();
    stage_ = PlannerStage::LoadingMacro;
    progress_ = 0.0;

    worker_ = std::thread([this, world, macro, withPairs, useVulkan, quantizeTo240]() mutable {
        const Settings& s = Settings::get();

        // Resolve options from the selected counting preset (the same path
        // startSolve uses), then apply the per-call overrides.
        sim::WindowCountOptions opts;
        s.applyTo(opts);
        opts.includeDependentPairs = withPairs && s.enableDependentPairs();
        opts.useVulkan = useVulkan && s.vulkanTurbo();
        opts.quantizeTo240 = quantizeTo240;
        if (opts.useVulkan) {
            opts.gpuSweep = [this, &world](const std::vector<sim::GameSnapshot>& snaps,
                                          const std::vector<uint8_t>&,
                                          const std::vector<sim::GpuWindowCandidate>& cands,
                                          std::vector<sim::GpuWindowResult>& out,
                                          std::string& deviceName) {
                return gpuService_.sweep(world, snaps, cands, out, deviceName);
            };
        }

        stage_ = PlannerStage::CountingWindows;

        sim::WindowCountReport rep = sim::countFrameWindows(
            world, macro, opts,
            [this](double f, const std::string& stageName) {
                progress_ = f;
                std::lock_guard lock(stateMutex_);
                statusLine_ = stageName;
            });

        if (cancel_.load()) return;

        char line[192];
        std::snprintf(line, sizeof(line),
                      "counted %u inputs | %u CBF | %u 1f | %u 2-3f | %u lenient",
                      rep.totalInputs, rep.cbfOnlyCount, rep.framePerfect1fCount,
                      rep.tight2to3fCount, rep.lenientCount);

        sim::NanPrecisionParams np;
        np.sigma0Ms = s.nanPrecisionSigmaMs();
        np.label = rep.presetName;
        auto nanPtr = std::make_unique<sim::NanPrecisionResult>(
            sim::computeNanPrecision(rep, np));

        auto macroPtr = std::make_unique<sim::MacroSequence>(std::move(macro));
        {
            std::lock_guard lock(stateMutex_);
            nan_ = std::move(nanPtr);
        }
        publish(std::make_unique<sim::WindowCountReport>(std::move(rep)),
                std::move(macroPtr), PlannerStage::Finished, line);
    });
}

void SimPlanner::startSolve(const sim::World& world, double searchTps) {
    joinWorker();
    stage_ = PlannerStage::SolvingLevel;
    progress_ = 0.0;

    worker_ = std::thread([this, world, searchTps]() {
        const Settings& s = Settings::get();

        sim::SearchOptions opts;
        opts.beamWidth = static_cast<uint32_t>(s.beamWidth());
        opts.maxTicks = 240u * 60u * 10u;
        opts.threads = static_cast<uint32_t>(s.threadCount());
        opts.targetTps = sim::tps::clampTps(searchTps);
        opts.pressCost = s.botPressCost();
        opts.minHoldMs = s.botMinHoldMs();
        opts.onLayer = [this](uint32_t, size_t, double p) { progress_ = p * 0.7; };

        sim::SearchResult res = sim::searchPath(world, opts);
        if (cancel_.load()) return;

        if (!res.ok) {
            publish(nullptr, nullptr, PlannerStage::Failed,
                    "pathfinder: " + res.message);
            return;
        }

        // Normalize the solution to the 240 Hz macro IR, then center it with
        // robustifyPlan() so the promoted macro sits in the middle of every
        // window instead of on the edge the search happened to find.
        sim::MacroSequence solved = res.macro;
        solved.sourceFormat = sim::MacroFormat::GDR;
        // Keep the search rate: a 6000 TPS solve stays a 6000 TPS macro, so
        // counting / playback / rendering all replay it at its own rate.
        const double solvedTps = sim::tps::clampTps(res.macro.macroTps);
        solved.sourceFps = solvedTps;
        solved.macroTps = solvedTps;
        for (sim::MacroEvent& e : solved.events) {
            e.subStepOffset = 0.0;
            e.timestampSec = static_cast<double>(e.step) / solvedTps;
        }
        {
            // Always center the in-memory handoff; whether it becomes the
            // active macro is what the auto-use setting controls.
            sim::RobustifyOptions ropts;
            sim::MacroSequence centered = sim::robustifyPlan(world, solved, ropts);
            if (!centered.events.empty()) solved = std::move(centered);
        }

        {
            std::lock_guard lock(stateMutex_);
            latestPathfindedMacro_ = solved;
            statusLine_ = pathfindedBadgeLocked();
        }

        // Promote + auto-count when the setting is on.
        if (s.autoUsePathfinded()) {
            usePathfindedMacro();
        }

        // Auto-count the solved macro with the selected counting preset.
        stage_ = PlannerStage::CountingWindows;
        sim::WindowCountOptions wopts;
        s.applyTo(wopts);
        if (wopts.useVulkan) {
            wopts.gpuSweep = [this, &world](const std::vector<sim::GameSnapshot>& snaps,
                                            const std::vector<uint8_t>&,
                                            const std::vector<sim::GpuWindowCandidate>& cands,
                                            std::vector<sim::GpuWindowResult>& out,
                                            std::string& deviceName) {
                return gpuService_.sweep(world, snaps, cands, out, deviceName);
            };
        }
        sim::WindowCountReport rep = sim::countFrameWindows(world, solved, wopts,
            [this](double f, const std::string&) { progress_ = 0.7 + f * 0.3; });

        if (cancel_.load()) return;

        {
            sim::NanPrecisionParams np;
            np.sigma0Ms = s.nanPrecisionSigmaMs();
            np.label = rep.presetName;
            std::lock_guard lock(stateMutex_);
            nan_ = std::make_unique<sim::NanPrecisionResult>(
                sim::computeNanPrecision(rep, np));
        }

        char line[192];
        std::snprintf(line, sizeof(line), "solved in %u layers | %u inputs | tightest %.3f ticks",
                      res.layersExpanded, rep.totalInputs, rep.minCbfWidthTicks);

        // Publish the macro that was actually counted (the centred
        // `solved`), not the raw search output in `res.macro`.
        publish(std::make_unique<sim::WindowCountReport>(std::move(rep)),
                std::make_unique<sim::MacroSequence>(std::move(solved)),
                PlannerStage::Finished, line);
    });
}

void SimPlanner::startRepair(const sim::World& world, sim::MacroSequence broken,
                             uint64_t fromTick) {
    joinWorker();
    stage_ = PlannerStage::SolvingLevel;

    worker_ = std::thread([this, world, broken = std::move(broken), fromTick]() {
        const Settings& s = Settings::get();

        sim::SearchOptions opts;
        opts.beamWidth = static_cast<uint32_t>(s.beamWidth());
        opts.threads = static_cast<uint32_t>(s.threadCount());

        sim::SearchResult res = sim::repairMacro(world, broken, fromTick, opts);
        if (cancel_.load()) return;

        if (!res.ok) {
            publish(nullptr, nullptr, PlannerStage::Failed,
                    "repair: " + res.message);
            return;
        }

        {
            std::lock_guard lock(stateMutex_);
            latestPathfindedMacro_ = res.macro;
        }
        publish(nullptr, std::make_unique<sim::MacroSequence>(std::move(res.macro)),
                PlannerStage::Finished, "macro repaired from tick " + std::to_string(fromTick));
    });
}


// ---------------------------------------------------------------------------
// Pathfinder handoff
// ---------------------------------------------------------------------------
bool SimPlanner::hasPathfindedMacro() const {
    std::lock_guard lock(stateMutex_);
    return latestPathfindedMacro_.has_value();
}

std::optional<sim::MacroSequence> SimPlanner::latestPathfindedMacro() const {
    std::lock_guard lock(stateMutex_);
    return latestPathfindedMacro_;
}

std::optional<sim::MacroSequence> SimPlanner::usePathfindedMacro() {
    std::function<void(const sim::MacroSequence&)> cb;
    std::optional<sim::MacroSequence> promoted;
    {
        std::lock_guard lock(stateMutex_);
        if (!latestPathfindedMacro_) return std::nullopt;
        activeMacro_ = latestPathfindedMacro_;
        activeSource_ = "pathfinded";
        promoted = activeMacro_;
        statusLine_ = pathfindedBadgeLocked();
        cb = onPromoted_;
    }
    if (cb && promoted) {
        const sim::MacroSequence copy = *promoted;
        geode::queueInMainThread([cb, copy]() { cb(copy); });
    }
    return promoted;
}

void SimPlanner::setPathfindedMacro(const sim::MacroSequence& macro) {
    std::lock_guard lock(stateMutex_);
    latestPathfindedMacro_ = macro;
    if (activeSource_ == "pathfinded") activeMacro_ = macro;
}

void SimPlanner::setLastMacro(const sim::MacroSequence& macro) {
    std::lock_guard lock(stateMutex_);
    macro_ = std::make_unique<sim::MacroSequence>(macro);
}

void SimPlanner::clearPathfindedMacro() {
    std::lock_guard lock(stateMutex_);
    latestPathfindedMacro_.reset();
    if (activeSource_ == "pathfinded") {
        activeMacro_.reset();
        activeSource_ = "none";
    }
}

std::string SimPlanner::pathfindedBadge() const {
    std::lock_guard lock(stateMutex_);
    return pathfindedBadgeLocked();
}

std::string SimPlanner::pathfindedBadgeLocked() const {
    if (!latestPathfindedMacro_) return "";
    return "[Pathfinded Solution - " +
           std::to_string(latestPathfindedMacro_->events.size()) + " inputs]";
}

size_t SimPlanner::pathfindedInputCount() const {
    std::lock_guard lock(stateMutex_);
    return latestPathfindedMacro_ ? latestPathfindedMacro_->events.size() : 0;
}

void SimPlanner::setActiveMacroSource(std::string label) {
    std::lock_guard lock(stateMutex_);
    activeSource_ = std::move(label);
    if (activeSource_ != "pathfinded") activeMacro_.reset();
}

void SimPlanner::setOnPathfindedPromoted(
    std::function<void(const sim::MacroSequence&)> cb) {
    std::lock_guard lock(stateMutex_);
    onPromoted_ = std::move(cb);
}

} // namespace fwa
