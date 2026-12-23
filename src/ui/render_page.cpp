#include "ui/render_page.hpp"
#include "ui/theme.hpp"

#include <Geode/Geode.hpp>

#include <filesystem>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>

#include "engine.hpp"
#include "settings.hpp"
#include "simplanner.hpp"
#include "sim/macro_parsers.hpp"
#include "sim/nan_precision.hpp"
#include "sim/robust.hpp"
#include "sim/synthetic.hpp"
#include "sim/tps.hpp"

namespace fwa {

using namespace geode::prelude;

namespace {

fwa::vid::Resolution nextResolution(fwa::vid::Resolution r) {
    switch (r) {
        case fwa::vid::Resolution::HD1080: return fwa::vid::Resolution::QHD1440;
        case fwa::vid::Resolution::QHD1440: return fwa::vid::Resolution::UHD4K;
        case fwa::vid::Resolution::UHD4K: return fwa::vid::Resolution::HD1080;
    }
    return fwa::vid::Resolution::HD1080;
}

const char* resolutionName(fwa::vid::Resolution r) {
    switch (r) {
        case fwa::vid::Resolution::HD1080: return "1080p";
        case fwa::vid::Resolution::QHD1440: return "1440p";
        case fwa::vid::Resolution::UHD4K: return "4K";
    }
    return "1080p";
}

const char* modeName(fwa::vid::HitbordersMode m) {
    switch (m) {
        case fwa::vid::HitbordersMode::Off: return "Hitborders: Off";
        case fwa::vid::HitbordersMode::OverlayOnGameplay: return "Hitborders: Overlay";
        case fwa::vid::HitbordersMode::FullShowcase: return "Hitborders: Full Showcase";
    }
    return "Hitborders: Off";
}

fwa::vid::HitbordersMode nextMode(fwa::vid::HitbordersMode m) {
    switch (m) {
        case fwa::vid::HitbordersMode::Off: return fwa::vid::HitbordersMode::OverlayOnGameplay;
        case fwa::vid::HitbordersMode::OverlayOnGameplay: return fwa::vid::HitbordersMode::FullShowcase;
        case fwa::vid::HitbordersMode::FullShowcase: return fwa::vid::HitbordersMode::Off;
    }
    return fwa::vid::HitbordersMode::Off;
}

} // namespace

RenderPage* RenderPage::create() {
    auto* ret = new RenderPage();
    if (ret && ret->init()) {
        ret->autorelease();
        return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
}

bool RenderPage::init() {
    const auto requestedSize = ui::fitPopupSize(420.0f, 252.0f);
    if (!Popup::init(requestedSize.width, requestedSize.height, "GJ_square01.png")) return false;

    const auto size = m_mainLayer->getContentSize();
    const auto c = size / 2.0f;
    const float sx = size.width / 420.0f;
    const float sy = size.height / 300.0f;
    ui::stylePopup(m_mainLayer, m_buttonMenu, size);

    auto* title = CCLabelBMFont::create("RENDER VIDEO", "bigFont.fnt");
    if (title) {
        title->setScale(0.58f);
        title->setColor(ccColor3B{244, 248, 255});
        title->setPosition(c + CCPoint(0.0f, 122.0f * sy));
        m_mainLayer->addChild(title, 2);
    }

    auto makeRow = [&](const char* caption, cocos2d::SEL_MenuHandler sel, float y) {
        auto* cap = CCLabelBMFont::create(caption, "bigFont.fnt");
        if (cap) {
            cap->setScale(0.28f);
            cap->setAnchorPoint({0.0f, 0.5f});
            cap->setPosition(c + CCPoint(-184.0f * sx, y * sy));
            cap->setColor(ccColor3B{166, 184, 205});
            m_mainLayer->addChild(cap, 2);
        }
        ui::addOutlinedButton(m_buttonMenu, this, sel, ">",
                              c + CCPoint(178.0f * sx, y * sy),
                              28.0f, 22.0f);
        auto* val = CCLabelBMFont::create("", "bigFont.fnt");
        if (val) {
            val->setScale(0.27f);
            val->setPosition(c + CCPoint(-4.0f * sx, y * sy));
            val->setWidth(165.0f * sx);
            val->setColor(ccColor3B{235, 241, 249});
            m_mainLayer->addChild(val, 2);
        }
        return val;
    };

    sourceLabel_ = makeRow("MACRO SOURCE", menu_selector(RenderPage::onCycleSourceClicked), 82.0f);
    resolutionLabel_ = makeRow("RESOLUTION", menu_selector(RenderPage::onCycleResolutionClicked), 46.0f);
    fpsLabel_ = makeRow("FRAME RATE", menu_selector(RenderPage::onCycleFpsClicked), 10.0f);
    modeLabel_ = makeRow("HITBORDERS", menu_selector(RenderPage::onCycleHitbordersModeClicked), -26.0f);

    ui::addOutlinedButton(m_buttonMenu, this,
        menu_selector(RenderPage::onStartRenderClicked), "Start Render",
        c + CCPoint(-72.0f * sx, -80.0f * sy), 126.0f, 24.0f, true);
    ui::addOutlinedButton(m_buttonMenu, this,
        menu_selector(RenderPage::onOpenFolderClicked), "Open Folder",
        c + CCPoint(72.0f * sx, -80.0f * sy), 112.0f, 24.0f);

    progressLabel_ = CCLabelBMFont::create("idle", "bigFont.fnt");
    if (progressLabel_) {
        progressLabel_->setScale(0.24f);
        progressLabel_->setPosition(c + CCPoint(0.0f, -112.0f * sy));
        progressLabel_->setWidth(size.width * 0.82f);
        progressLabel_->setColor(ccColor3B{130, 194, 222});
        m_mainLayer->addChild(progressLabel_, 2);
    }

    // Initial values from the settings the user already chose elsewhere.
    const std::string res = Settings::get().videoResolution();
    resolution_ = res == "4k" || res == "4K" ? fwa::vid::Resolution::UHD4K
                : res == "1440p" ? fwa::vid::Resolution::QHD1440
                                 : fwa::vid::Resolution::HD1080;
    fps_ = Settings::get().videoFps() >= 120 ? fwa::vid::FrameRate::Fps120
                                             : fwa::vid::FrameRate::Fps60;
    const std::string m = Settings::get().videoHitbordersMode();
    mode_ = m == "off" ? fwa::vid::HitbordersMode::Off
          : m == "overlay" ? fwa::vid::HitbordersMode::OverlayOnGameplay
                           : fwa::vid::HitbordersMode::FullShowcase;

    refreshSources();
    return true;
}

void RenderPage::refreshSources() {
    sources_.clear();

    sim::MacroSequence inMemory;
    const bool hasInMemory =
        SimPlanner::get().latestPathfindedMacro().has_value();
    if (hasInMemory) {
        sources_.push_back({MacroSource::PathfindedInMemory,
                            SimPlanner::get().pathfindedBadge(), std::string{}});
    }
    const sim::MacroSequence* loaded = SimPlanner::get().lastMacro();
    if (loaded && !loaded->events.empty()) {
        sources_.push_back({MacroSource::CurrentlyLoaded,
                            "Currently Loaded (" + std::to_string(loaded->events.size()) +
                                " inputs)",
                            std::string{}});
    }
    if (auto* mod = Mod::get()) {
        std::error_code ec;
        const auto dir = mod->getSaveDir() / "macros";
        if (std::filesystem::exists(dir, ec)) {
            for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                sources_.push_back({MacroSource::FileInMacrosFolder,
                                    entry.path().filename().string(),
                                    entry.path().string()});
            }
        }
    }
    if (sources_.empty()) {
        sources_.push_back({MacroSource::CurrentlyLoaded, "(no macro available)", std::string{}});
    }
    if (sourceIndex_ >= sources_.size()) sourceIndex_ = 0;
    rebuildLabels();
}

void RenderPage::rebuildLabels() {
    if (sourceLabel_ && !sources_.empty()) {
        sourceLabel_->setString(sources_[sourceIndex_].displayName.c_str());
    }
    if (resolutionLabel_) resolutionLabel_->setString(resolutionName(resolution_));
    if (fpsLabel_) {
        fpsLabel_->setString(fps_ == fwa::vid::FrameRate::Fps120 ? "120 FPS" : "60 FPS");
    }
    if (modeLabel_) modeLabel_->setString(modeName(mode_));
    if (progressLabel_) progressLabel_->setString(statusText_.c_str());
}

void RenderPage::onCycleSource() {
    if (sources_.empty()) return;
    sourceIndex_ = (sourceIndex_ + 1) % sources_.size();
    rebuildLabels();
}

void RenderPage::onCycleResolution() {
    resolution_ = nextResolution(resolution_);
    Settings::get().setVideoResolution(
        resolution_ == fwa::vid::Resolution::UHD4K ? "4k"
        : resolution_ == fwa::vid::Resolution::QHD1440 ? "1440p" : "1080p");
    rebuildLabels();
}

void RenderPage::onCycleFps() {
    fps_ = fps_ == fwa::vid::FrameRate::Fps60 ? fwa::vid::FrameRate::Fps120
                                             : fwa::vid::FrameRate::Fps60;
    Settings::get().setVideoFps(fps_ == fwa::vid::FrameRate::Fps120 ? 120 : 60);
    rebuildLabels();
}

void RenderPage::onCycleHitbordersMode() {
    mode_ = nextMode(mode_);
    Settings::get().setVideoHitbordersMode(
        mode_ == fwa::vid::HitbordersMode::Off ? "off"
        : mode_ == fwa::vid::HitbordersMode::OverlayOnGameplay ? "overlay" : "full");
    rebuildLabels();
}

bool RenderPage::resolveSelectedMacro(sim::MacroSequence& out) const {
    if (sources_.empty()) return false;
    const MacroSourceEntry& src = sources_[sourceIndex_];
    switch (src.kind) {
        case MacroSource::PathfindedInMemory: {
            auto m = SimPlanner::get().latestPathfindedMacro();
            if (!m) return false;
            out = std::move(*m);
            return true;
        }
        case MacroSource::CurrentlyLoaded: {
            const auto* m = SimPlanner::get().lastMacro();
            if (!m || m->events.empty()) return false;
            out = *m;
            return true;
        }
        case MacroSource::FileInMacrosFolder: {
            sim::MacroLoadResult r = sim::loadMacroFromFile(src.path);
            if (!r.ok) return false;
            out = std::move(r.macro);
            return true;
        }
    }
    return false;
}

fwa::vid::RenderScene RenderPage::buildScene(const sim::MacroSequence& macro) const {
    fwa::vid::RenderScene sc;
    sc.world = Engine::get().attached() ? Engine::get().world()
                                        : sim::makeFlatTestWorld(4000.0, true);
    sc.macro = macro;

    sim::ReplayOptions ro;
    ro.recordTrajectory = true;
    sim::ReplayResult rr = sim::replayMacro(sc.world, macro, ro);
    for (const auto& t : rr.trajectory) sc.trajectory.push_back(sim::Vec2{t.x, t.y});

    for (const sim::MacroEvent& e : macro.events) {
        sim::ClickNode c;
        c.down = e.down;
        if (e.step < rr.trajectory.size()) {
            c.x = rr.trajectory[e.step].x;
            c.y = rr.trajectory[e.step].y;
        }
        sc.clicks.push_back(c);
    }

    sim::PlayerState ps;
    ps.x = rr.finalX;
    ps.y = rr.finalY;
    sim::HitborderOptions hopts;
    sc.hitborders = sim::buildHitborderProjection(sc.world, &ps, &sc.trajectory,
                                                  &sc.clicks, hopts);

    sim::WindowCountOptions wo;
    Settings::get().applyTo(wo);
    sc.windows = sim::countFrameWindows(sc.world, macro, wo);

    sim::NanPrecisionParams np;
    np.sigma0Ms = Settings::get().nanPrecisionSigmaMs();
    sim::NanPrecisionResult nr = sim::computeNanPrecision(sc.windows, np);
    sc.rawSigmaPerSec = nr.rawPrecisionSigmaPerSec;
    sc.nerveSigmaPerSec = nr.nerveInflatedSigmaPerSec;
    sc.topPercent = nr.solvedPClear * 100.0;

    sc.macroTps = macro.macroTps;
    sc.searchTps = sc.windows.macroTps > 0.0 ? sc.windows.macroTps
                                             : Settings::get().searchTps();

    // NaN width conversion uses the macro's own rate, not the 240 Hz constant.
    for (size_t i = 0; i < sc.clicks.size() && i < sc.windows.inputs.size(); ++i) {
        const auto& in = sc.windows.inputs[i];
        sc.clicks[i].widthMs = in.cbfWidthMs > 0.0
                                   ? in.cbfWidthMs
                                   : sim::tps::ticksToMs(in.cbfWidthTicks,
                                                         sc.windows.macroTps);
    }
    sc.legendRows.push_back("Hitborders (Accurate Gaps)");
    for (uint32_t i = 0; i < sim::kNanTierCount; ++i) {
        sc.legendRows.emplace_back(sim::nanTier(i).legendLabel);
    }
    return sc;
}

void RenderPage::onStartRender() {
    if (rendering_) return;
    rendering_ = true;
    statusText_ = "preparing...";
    rebuildLabels();
    startRenderThread();
}

void RenderPage::startRenderThread() {
    // Keep the popup alive while the worker runs: the detached thread's
    // queueInMainThread callbacks capture `this`, and the completion
    // callback releases the extra retain. The retain must be paired on
    // every exit path below, including exceptions from scene building.
    this->retain();

    sim::MacroSequence macro;
    if (!resolveSelectedMacro(macro)) {
        statusText_ = "no macro to render";
        rendering_ = false;
        rebuildLabels();
        this->release();
        return;
    }

    fwa::vid::RenderScene scene;
    try {
        scene = buildScene(macro);
    } catch (...) {
        statusText_ = "failed to build render scene";
        rendering_ = false;
        rebuildLabels();
        this->release();
        return;
    }
    const fwa::vid::Resolution res = resolution_;
    const fwa::vid::FrameRate fps = fps_;
    const fwa::vid::HitbordersMode mode = mode_;
    const bool nvenc = Settings::get().videoUseNvenc();

    std::thread([this, scene, res, fps, mode, nvenc]() {
        fwa::vid::RenderConfig cfg;
        cfg.resolution = res;
        cfg.fps = fps;
        cfg.mode = mode;
        cfg.useNvenc = nvenc;
        cfg.dimOpacity = Settings::get().hitbordersOpacity();
        const double lengthSec = static_cast<double>(scene.trajectory.size()) / 240.0;
        fwa::vid::finalizeConfig(cfg, lengthSec);

        const auto dir = Mod::get()->getSaveDir() / "renders";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        cfg.outputPath = (dir / "framewindow_render.mp4").string();

        fwa::vid::VideoRenderer vr;
        vr.configure(cfg);

        // Progress is throttled and published on the main thread: the worker
        // must never touch cocos2d objects directly.
        auto lastPush = std::make_shared<std::atomic<int>>(-1);
        auto outcome = vr.renderVideo(scene, [this, lastPush](float f) {
            const int pct = static_cast<int>(f * 100.0f);
            if (pct == lastPush->load(std::memory_order_relaxed)) return;
            lastPush->store(pct, std::memory_order_relaxed);
            geode::queueInMainThread([this, pct]() {
                statusText_ = "rendering " + std::to_string(pct) + "%";
                rebuildLabels();
            });
        });

        std::string line = outcome.ok
            ? std::string("done: ") + std::to_string(outcome.frames) + " frames" +
                  (outcome.usedFfmpeg ? (outcome.usedNvenc ? " (nvenc)" : " (x264)") : " (PNG fallback)")
            : "failed: " + outcome.error;
        geode::queueInMainThread([this, line]() {
            statusText_ = line;
            rendering_ = false;
            rebuildLabels();
            Notification::create(line, NotificationIcon::Success)->show();
            this->release();
        });
    }).detach();
}

void RenderPage::onOpenFolder() {
    if (auto* mod = Mod::get()) {
        const auto dir = mod->getSaveDir() / "renders";
        // Keep the API surface minimal: show the path instead of shelling out.
        geode::createQuickPopup(
            "Render folder",
            ("Renders are written to:\n" + dir.string()).c_str(),
            "OK", nullptr, nullptr);
    }
}

// Menu thunks.
void RenderPage::onCycleSourceClicked(CCObject*) { onCycleSource(); }
void RenderPage::onCycleResolutionClicked(CCObject*) { onCycleResolution(); }
void RenderPage::onCycleFpsClicked(CCObject*) { onCycleFps(); }
void RenderPage::onCycleHitbordersModeClicked(CCObject*) { onCycleHitbordersMode(); }
void RenderPage::onStartRenderClicked(CCObject*) { onStartRender(); }
void RenderPage::onOpenFolderClicked(CCObject*) { onOpenFolder(); }

} // namespace fwa
