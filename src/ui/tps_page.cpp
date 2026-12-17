#include "ui/tps_page.hpp"
#include "ui/theme.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "engine.hpp"
#include "settings.hpp"
#include "simplanner.hpp"
#include "sim/tps.hpp"

namespace fwa {

bool foreignBypassDetected = false;

using namespace geode::prelude;

namespace {

// Next quick-pick either up or wraps back to 240.
double nextPresetRate(double current, bool forward) {
    int idx = -1;
    for (uint32_t i = 0; i < sim::tps::kPresetCount; ++i) {
        if (std::abs(sim::tps::kPresetRates[i] - current) < 0.5) { idx = static_cast<int>(i); break; }
    }
    if (idx < 0) return forward ? sim::tps::kPresetRates[0]
                                : sim::tps::kPresetRates[sim::tps::kPresetCount - 1];
    if (forward) return sim::tps::kPresetRates[(idx + 1) % static_cast<int>(sim::tps::kPresetCount)];
    return sim::tps::kPresetRates[(idx + static_cast<int>(sim::tps::kPresetCount) - 1) %
                                  static_cast<int>(sim::tps::kPresetCount)];
}

std::string tpsLabel(double tps) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.0f TPS (%.4f ms/step)", tps, sim::tps::msPerStep(tps));
    return buf;
}

} // namespace

TpsPage* TpsPage::create() {
    auto* ret = new TpsPage();
    if (ret && ret->init()) {
        ret->autorelease();
        return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
}

bool TpsPage::init() {
    const auto requestedSize = ui::fitPopupSize(420.0f, 260.0f);
    if (!Popup::init(requestedSize.width, requestedSize.height, "GJ_square01.png")) return false;

    const auto size = m_mainLayer->getContentSize();
    const auto c = size / 2.0f;
    const float sx = size.width / 460.0f;
    const float sy = size.height / 340.0f;
    ui::stylePopup(m_mainLayer, m_buttonMenu, size);

    auto* title = CCLabelBMFont::create("TPS & SEARCH RATE", "bigFont.fnt");
    if (title) {
        title->setScale(0.56f);
        title->setColor(ccColor3B{244, 248, 255});
        title->setPosition(c + CCPoint(0.0f, 148.0f * sy));
        m_mainLayer->addChild(title, 2);
    }

    const float left = -190.0f;
    auto makeLabel = [&](float x, float y, float scale) {
        auto* lbl = CCLabelBMFont::create("", "bigFont.fnt");
        if (lbl) {
            lbl->setScale(scale);
            lbl->setAnchorPoint(CCPoint(0.0f, 0.5f));
            lbl->setPosition(c + CCPoint(x * sx, y * sy));
            lbl->setWidth(size.width * 0.48f);
            lbl->setColor(ccColor3B{196, 208, 224});
            m_mainLayer->addChild(lbl, 2);
        }
        return lbl;
    };

    auto makeButton = [&](const char* text, float x, float y,
                          cocos2d::SEL_MenuHandler sel) {
        const auto len = std::strlen(text);
        const float width = len > 16 ? 146.0f : len > 10 ? 98.0f : 76.0f;
        return ui::addOutlinedButton(m_buttonMenu, this, sel, text,
                                     c + CCPoint(x * sx, y * sy),
                                     width * sx, 21.0f, false);
    };

    // ---- Macro TPS block ---------------------------------------------
    makeLabel(left, 104.0f, 0.32f)->setString("MACRO TPS");
    macroSummaryLabel_ = makeLabel(left, 90.0f, 0.25f);
    macroTpsLabel_ = makeLabel(left, 66.0f, 0.29f);

    makeButton("Cycle", 110.0f, 66.0f, menu_selector(TpsPage::onCycleMacroClicked));
    makeButton("Apply", 170.0f, 66.0f, menu_selector(TpsPage::onApplyMacroTpsClicked));
    makeButton("Count @ Macro TPS", 0.0f, 34.0f, menu_selector(TpsPage::onCountClicked));
    makeButton("Raw Mapping", 158.0f, 34.0f, menu_selector(TpsPage::onRawMappingClicked));

    // ---- Bot search TPS block -----------------------------------------
    makeLabel(left, 4.0f, 0.32f)->setString("BOT SEARCH TPS");
    searchTpsLabel_ = makeLabel(left, -18.0f, 0.29f);
    bypassLabel_ = makeLabel(left, -42.0f, 0.27f);
    replayModeLabel_ = makeLabel(left, -64.0f, 0.27f);

    makeButton("Cycle", 170.0f, -18.0f, menu_selector(TpsPage::onCycleSearchClicked));
    makeButton("Bypass", 106.0f, -42.0f, menu_selector(TpsPage::onToggleBypassClicked));
    makeButton("Mode", 106.0f, -64.0f, menu_selector(TpsPage::onCycleReplayModeClicked));
    makeButton("Solve @ Search TPS", 0.0f, -94.0f, menu_selector(TpsPage::onSolveClicked));

    // ---- Guardrails ----------------------------------------------------
    guardrailLabel_ = makeLabel(left, -122.0f, 0.23f);
    if (guardrailLabel_) guardrailLabel_->setWidth(size.width * 0.91f);
    statusLabel_ = makeLabel(left, -152.0f, 0.23f);
    if (statusLabel_) statusLabel_->setWidth(size.width * 0.91f);

    refresh();
    return true;
}

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------
void TpsPage::refresh() {
    macroTps_ = Settings::get().macroTps();
    searchTps_ = Settings::get().searchTps();
    rebuildLabels();
}

std::string TpsPage::macroSummary() const {
    // Prefer the in-memory pathfinded macro, then the loaded one.
    const sim::MacroSequence* macro = nullptr;
    const auto pathfinded = SimPlanner::get().latestPathfindedMacro();
    if (pathfinded) {
        const double dur = pathfinded->durationSeconds();
        char buf[192];
        std::snprintf(buf, sizeof(buf), "%zu events | %.0f TPS detected | %.3f s",
                      pathfinded->events.size(), pathfinded->macroTps, dur);
        return buf;
    }
    macro = SimPlanner::get().lastMacro();
    if (macro) {
        char buf[192];
        std::snprintf(buf, sizeof(buf), "%zu events | %.0f TPS detected | %.3f s",
                      macro->events.size(), macro->macroTps, macro->durationSeconds());
        return buf;
    }
    return "no macro loaded";
}

std::string TpsPage::guardrailText() const {
    // High-TPS hint block.
    std::string out;
    char buf[512];

    const double recommendedPress = std::max(0.0, Settings::get().botPressCost());
    const double recommendedHold = Settings::get().botMinHoldMs();
    const uint32_t stepsPerFrame =
        static_cast<uint32_t>(std::lround(searchTps_ / sim::tps::kNativeTps));

    if (searchTps_ >= 2400.0) {
        std::snprintf(buf, sizeof(buf),
                      "HIGH TPS: %.0f steps/s (~%u per 240 Hz frame). Expect a "
                      "large CPU step volume; raise press cost (now %.2f) or the "
                      "minimum hold (now %.1f ms) to avoid 1/%.0fs flutter.",
                      searchTps_, stepsPerFrame, recommendedPress, recommendedHold,
                      searchTps_);
        out += buf;
    } else {
        std::snprintf(buf, sizeof(buf),
                      "%.0f TPS = %u step(s) per 240 Hz frame, %.0f per frame at 60 FPS.",
                      searchTps_, stepsPerFrame,
                      searchTps_ / 60.0);
        out += buf;
    }

    if (foreignBypassModLoaded()) {
        out += std::string("\nCONFLICT: another TPS bypass / CBF mod is loaded. "
                           "Disable its override so FWA's step accumulation owns the rate.");
    }

    if (!Settings::get().tpsBypassEnabled()) {
        out += std::string("\nTPS bypass override is OFF: replay snaps to stock 240 Hz.");
    }
    return out;
}

bool TpsPage::foreignBypassModLoaded() const {
    // Mod-list APIs have moved between Geode versions, so the page does not
    // query the loader directly. Instead, main.cpp sets this flag when it sees
    // a known bypass/CBF mod is installed (checked once at mod load, where the
    // dependency metadata is available) — see fwa::setForeignBypassDetected().
    return foreignBypassDetected;
}

void TpsPage::rebuildLabels() {
    if (macroSummaryLabel_) macroSummaryLabel_->setString(macroSummary().c_str());
    if (macroTpsLabel_) macroTpsLabel_->setString(tpsLabel(macroTps_).c_str());
    if (searchTpsLabel_) searchTpsLabel_->setString(tpsLabel(searchTps_).c_str());

    if (bypassLabel_) {
        const bool on = Settings::get().tpsBypassEnabled();
        char buf[128];
        std::snprintf(buf, sizeof(buf), "TPS Bypass Override: %s", on ? "ON" : "OFF");
        bypassLabel_->setString(buf);
    }
    if (replayModeLabel_) {
        const bool match = Settings::get().matchBotSearchTps();
        replayModeLabel_->setString(match ? "Replay: Match Bot Search TPS"
                                          : "Replay: Quantize to 240 Hz");
    }
    if (guardrailLabel_) guardrailLabel_->setString(guardrailText().c_str());
    if (statusLabel_) statusLabel_->setString(status_.c_str());
}

// ---------------------------------------------------------------------------
// Macro actions
// ---------------------------------------------------------------------------
void TpsPage::cycleMacroPreset() {
    macroTps_ = nextPresetRate(macroTps_, true);
    rebuildLabels();
}

void TpsPage::applyMacroTps() {
    const double tps = sim::tps::clampTps(macroTps_);
    Settings::get().setMacroTps(tps);

    auto promoted = SimPlanner::get().latestPathfindedMacro();
    if (promoted) {
        sim::MacroSequence m = *promoted;
        if (Settings::get().matchBotSearchTps()) {
            m.rescaleToTps(tps);
        } else {
            m.quantizeTo240();
        }
        SimPlanner::get().setPathfindedMacro(m);
        status_ = std::string("rescaled in-memory solve to ") + std::to_string(static_cast<int>(tps)) + " TPS";
    } else if (const sim::MacroSequence* loaded = SimPlanner::get().lastMacro()) {
        sim::MacroSequence m = *loaded;
        if (Settings::get().matchBotSearchTps()) m.rescaleToTps(tps);
        else m.quantizeTo240();
        SimPlanner::get().setLastMacro(m);
        status_ = std::string("rescaled loaded macro to ") + std::to_string(static_cast<int>(tps)) + " TPS";
    } else {
        status_ = "no macro to rescale";
    }
    rebuildLabels();
}

void TpsPage::toggleRawMapping() {
    // "Keep Native / Raw Step Mapping": interpret the same step indices at the
    // new rate instead of rescaling them.
    const double tps = sim::tps::clampTps(macroTps_);
    Settings::get().setMacroTps(tps);
    if (auto promoted = SimPlanner::get().latestPathfindedMacro()) {
        sim::MacroSequence m = *promoted;
        m.reinterpretAtTps(tps);
        SimPlanner::get().setPathfindedMacro(m);
        status_ = "raw step mapping (indices unchanged, rate reinterpreted)";
    } else if (const sim::MacroSequence* loaded = SimPlanner::get().lastMacro()) {
        sim::MacroSequence m = *loaded;
        m.reinterpretAtTps(tps);
        SimPlanner::get().setLastMacro(m);
        status_ = "raw step mapping (indices unchanged, rate reinterpreted)";
    } else {
        status_ = "no macro for raw mapping";
    }
    rebuildLabels();
}

// ---------------------------------------------------------------------------
// Search actions
// ---------------------------------------------------------------------------
void TpsPage::cycleSearchPreset() {
    searchTps_ = nextPresetRate(searchTps_, true);
    Settings::get().setSearchTps(searchTps_);
    rebuildLabels();
}

void TpsPage::toggleTpsBypass() {
    const bool next = !Settings::get().tpsBypassEnabled();
    Settings::get().setTpsBypassEnabled(next);
    Engine::get().setTpsOverride(next, Settings::get().searchTps());
    status_ = next ? "TPS bypass ON" : "TPS bypass OFF";
    rebuildLabels();
}

void TpsPage::cycleReplayMode() {
    const bool next = !Settings::get().matchBotSearchTps();
    Settings::get().setMatchBotSearchTps(next);
    status_ = next ? "replay at bot search TPS" : "replay quantized to 240 Hz";
    rebuildLabels();
}

void TpsPage::startSolveAtSearchTps() {
    if (!Engine::get().attached()) {
        status_ = "no level attached";
        rebuildLabels();
        return;
    }
    SimPlanner::get().startSolve(Engine::get().world(), sim::tps::clampTps(searchTps_));
    status_ = "solving at " + std::to_string(static_cast<int>(searchTps_)) + " TPS...";
    rebuildLabels();
}

void TpsPage::startCountAtMacroTps() {
    if (!Engine::get().attached()) {
        status_ = "no level attached";
        rebuildLabels();
        return;
    }
    // Count with the macro at its own rate, or quantized when the replay mode
    // says so.
    const bool quantize = !Settings::get().matchBotSearchTps();
    sim::MacroSequence macro;
    if (auto p = SimPlanner::get().latestPathfindedMacro()) macro = *p;
    else if (const auto* l = SimPlanner::get().lastMacro()) macro = *l;
    if (!macro.empty() && !quantize &&
        std::abs(macro.macroTps - sim::tps::clampTps(macroTps_)) > 1e-6) {
        if (Settings::get().tpsBypassEnabled()) macro.rescaleToTps(macroTps_);
    }
    SimPlanner::get().startCount(Engine::get().world(), std::move(macro),
                                 Settings::get().enableDependentPairs(),
                                 Settings::get().vulkanTurbo(), quantize);
    status_ = quantize ? "counting (quantized to 240 Hz)" : "counting at macro TPS";
    rebuildLabels();
}

// Menu thunks.
void TpsPage::onCycleMacroClicked(CCObject*) { cycleMacroPreset(); }
void TpsPage::onApplyMacroTpsClicked(CCObject*) { applyMacroTps(); }
void TpsPage::onRawMappingClicked(CCObject*) { toggleRawMapping(); }
void TpsPage::onCycleSearchClicked(CCObject*) { cycleSearchPreset(); }
void TpsPage::onToggleBypassClicked(CCObject*) { toggleTpsBypass(); }
void TpsPage::onCycleReplayModeClicked(CCObject*) { cycleReplayMode(); }
void TpsPage::onSolveClicked(CCObject*) { startSolveAtSearchTps(); }
void TpsPage::onCountClicked(CCObject*) { startCountAtMacroTps(); }

} // namespace fwa
