#include "ui/menu.hpp"
#include "ui/theme.hpp"

#include <algorithm>
#include "hitborder_view.hpp"
#include "ui/render_page.hpp"
#include "ui/tps_page.hpp"
#include "engine.hpp"
#include "simplanner.hpp"
#include "settings.hpp"
#include "sim/robust.hpp"
#include "sim/macro_parsers.hpp"
#include "sim/window_counter.hpp"

#include <filesystem>
#include <fstream>

namespace fwa {

using namespace geode::prelude;

MainMenu::~MainMenu() {
    // Never fire the finish callback on a destroyed menu.
    SimPlanner::get().removeOnFinished(finishedSub_);
}

MainMenu* MainMenu::create() {
    auto* ret = new MainMenu();
    if (ret && ret->init()) {
        ret->autorelease();
        return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
}

bool MainMenu::init() {
    const auto requestedSize = ui::fitPopupSize(420.0f, 246.0f);
    if (!Popup::init(requestedSize.width, requestedSize.height, "GJ_square01.png")) return false;

    const auto size = m_mainLayer->getContentSize();
    const auto center = size / 2.0f;
    const float layoutScale = std::min(1.0f, size.height / 246.0f);
    ui::stylePopup(m_mainLayer, m_buttonMenu, size);

    auto* title = CCLabelBMFont::create("FRAME WINDOW ANALYZER", "bigFont.fnt");
    if (title) {
        title->setPosition({center.width, size.height - 23.0f * layoutScale});
        title->setScale(0.58f * layoutScale);
        title->setColor(ccColor3B{244, 248, 255});
        m_mainLayer->addChild(title, 2);
    }
    auto* subtitle = CCLabelBMFont::create("COUNT  /  SOLVE  /  EXPORT", "bigFont.fnt");
    if (subtitle) {
        subtitle->setPosition({center.width, size.height - 40.0f * layoutScale});
        subtitle->setScale(0.22f * layoutScale);
        subtitle->setColor(ccColor3B{112, 198, 232});
        m_mainLayer->addChild(subtitle, 2);
    }

    const float buttonWidth = std::min(118.0f, size.width * 0.29f);
    const float buttonHeight = 22.0f * layoutScale;
    const float columnLeft = size.width * 0.18f;
    const float columnMid = size.width * 0.50f;
    const float columnRight = size.width * 0.82f;
    const float row1 = size.height - 71.0f * layoutScale;
    const float row2 = size.height - 99.0f * layoutScale;
    const float row3 = size.height - 127.0f * layoutScale;
    const float row4 = size.height - 155.0f * layoutScale;

    auto addButton = [&](const char* text, float x, float y,
                         cocos2d::SEL_MenuHandler callback, bool accent = false) {
        return ui::addOutlinedButton(m_buttonMenu, this, callback, text,
                                     {x, y}, buttonWidth, buttonHeight, accent);
    };

    // Primary actions: compact three-column rows remain inside the viewport at
    // the game's common 480x270 design resolution.
    addButton("Count Windows", columnLeft, row1,
              menu_selector(MainMenu::onCountClicked), true);
    addButton("Count + Pairs", columnMid, row1,
              menu_selector(MainMenu::onCountPairsClicked), true);
    addButton("Solve Level", columnRight, row1,
              menu_selector(MainMenu::onSolveClicked), true);

    addButton("Center Macro", columnLeft, row2,
              menu_selector(MainMenu::onCenterClicked));
    addButton("Browse Macro", columnMid, row2,
              menu_selector(MainMenu::onBrowseClicked));
    auto* useBtn = addButton("Use Solve", columnRight, row2,
                             menu_selector(MainMenu::onUsePathfindedClicked));
    if (useBtn) {
        useBtn->setID("use-pathfinded");
        useBtn->setEnabled(SimPlanner::get().hasPathfindedMacro());
    }

    addButton("Export GDR", columnLeft, row3,
              menu_selector(MainMenu::onExportGdrClicked));
    addButton("Export JSON", columnMid, row3,
              menu_selector(MainMenu::onExportJsonClicked));
    addButton("Render Video", columnRight, row3,
              menu_selector(MainMenu::onRenderVideoClicked));

    addButton("TPS & Search", columnLeft, row4,
              menu_selector(MainMenu::onTpsPageClicked));
    addButton("Count Preset", columnMid, row4,
              menu_selector(MainMenu::onCountPresetClicked));
    addButton("Hitborders", columnRight, row4,
              menu_selector(MainMenu::onToggleHitbordersClicked));

    // Preset cycling and the hitborder dim control get their own calm footer
    // strip rather than being pushed off the bottom of a tall popup.
    auto* presetButton = ui::addOutlinedButton(
        m_buttonMenu, this, menu_selector(MainMenu::onCyclePresetClicked),
        "Preset", {size.width * 0.19f, 60.0f * layoutScale},
        82.0f * layoutScale, 20.0f * layoutScale, true);
    if (presetButton) presetButton->setID("counting-preset");

    presetLabel_ = CCLabelBMFont::create("", "bigFont.fnt");
    if (presetLabel_) {
        presetLabel_->setScale(0.22f * layoutScale);
        presetLabel_->setAnchorPoint({0.0f, 0.5f});
        presetLabel_->setPosition({size.width * 0.31f, 60.0f * layoutScale});
        presetLabel_->setWidth(size.width * 0.64f);
        presetLabel_->setColor(ccColor3B{190, 205, 222});
        m_mainLayer->addChild(presetLabel_, 2);
    }

    auto* dimLabel = CCLabelBMFont::create("HITBORDER DIM", "bigFont.fnt");
    if (dimLabel) {
        dimLabel->setScale(0.21f * layoutScale);
        dimLabel->setPosition({size.width * 0.24f, 35.0f * layoutScale});
        dimLabel->setColor(ccColor3B{160, 178, 198});
        m_mainLayer->addChild(dimLabel, 2);
    }

    auto* slider = geode::SliderNode::create(
        [](geode::SliderNode* sender, float value) {
            const float opacity = std::clamp(value / 100.0f, 0.0f, 1.0f);
            Settings::get().setHitbordersOpacity(opacity);
            if (g_hitborders) g_hitborders->setBackgroundDim(opacity);
            (void)sender;
        });
    if (slider) {
        slider->setMin(0.0f);
        slider->setMax(100.0f);
        slider->setValue(Settings::get().hitbordersOpacity() * 100.0f);
        slider->setSnapStep(1.0f);
        slider->setPosition({size.width * 0.68f, 35.0f * layoutScale});
        slider->setScale(0.52f * layoutScale);
        slider->setID("opacity-slider");
        m_mainLayer->addChild(slider, 2);
    }

    auto* statusLbl = CCLabelBMFont::create("ready", "bigFont.fnt");
    if (statusLbl) {
        statusLbl->setScale(0.19f * layoutScale);
        statusLbl->setAnchorPoint({0.0f, 0.5f});
        statusLbl->setPosition({13.0f, 14.0f * layoutScale});
        statusLbl->setWidth(size.width * 0.46f);
        statusLbl->setID("status-label");
        statusLbl->setColor(ccColor3B{158, 173, 191});
        m_mainLayer->addChild(statusLbl, 2);
    }

    sourceBadge_ = CCLabelBMFont::create("", "bigFont.fnt");
    if (sourceBadge_) {
        sourceBadge_->setScale(0.19f * layoutScale);
        sourceBadge_->setAnchorPoint({1.0f, 0.5f});
        sourceBadge_->setPosition({size.width - 13.0f, 14.0f * layoutScale});
        sourceBadge_->setWidth(size.width * 0.48f);
        sourceBadge_->setID("source-badge");
        sourceBadge_->setColor(ccColor3B{115, 195, 225});
        m_mainLayer->addChild(sourceBadge_, 2);
    }

    finishedSub_ = SimPlanner::get().addOnFinished([this]() {
        if (auto* l = m_mainLayer ? m_mainLayer->getChildByID("status-label") : nullptr) {
            if (auto* lbl = typeinfo_cast<CCLabelBMFont*>(l)) {
                lbl->setString(SimPlanner::get().statusLine().c_str());
            }
        }
        refreshStatus();
    });

    refreshPresetLabel();
    refreshStatus();
    return true;
}

void MainMenu::setMacroPath(const std::string& path) {
    macroPath_ = path;
    sim::MacroLoadResult load = sim::loadMacroFromFile(path);
    if (load.ok) {
        macro_ = std::move(load.macro);
        refreshStatus();
    }
}

void MainMenu::refreshStatus() {
    auto* lbl = m_mainLayer ? m_mainLayer->getChildByID("status-label") : nullptr;
    if (lbl && typeinfo_cast<CCLabelBMFont*>(lbl)) {
        char buf[192];
        const bool pathfinded = SimPlanner::get().hasPathfindedMacro();
        if (pathfinded) {
            std::snprintf(buf, sizeof(buf), "in-memory solve: %zu inputs",
                          SimPlanner::get().pathfindedInputCount());
        } else if (!macroPath_.empty() && !macro_.events.empty()) {
            std::snprintf(buf, sizeof(buf), "%s | %s | %zu events",
                          std::filesystem::path(macroPath_).filename().string().c_str(),
                          sim::macroFormatName(macro_.sourceFormat),
                          macro_.events.size());
        } else {
            std::snprintf(buf, sizeof(buf), "no macro loaded");
        }
        static_cast<CCLabelBMFont*>(lbl)->setString(buf);
    }

    if (sourceBadge_) {
        std::string badge = SimPlanner::get().pathfindedBadge();
        if (badge.empty()) badge = "source: loaded macro";
        // TPS readout: macro rate and the bot search rate side by side.
        char tpsBuf[128];
        std::snprintf(tpsBuf, sizeof(tpsBuf), " | %.0f/%.0f TPS",
                      Settings::get().macroTps(), Settings::get().searchTps());
        badge += tpsBuf;
        sourceBadge_->setString(badge.c_str());
    }
    if (auto* useBtn = m_buttonMenu ? m_buttonMenu->getChildByID("use-pathfinded") : nullptr) {
        if (auto* item = typeinfo_cast<CCMenuItemSpriteExtra*>(useBtn)) {
            item->setEnabled(SimPlanner::get().hasPathfindedMacro());
        }
    }
    refreshPresetLabel();
}

void MainMenu::refreshPresetLabel() {
    if (!presetLabel_) return;
    const sim::CountingPresetConfig& cfg =
        sim::countingPresetConfig(Settings::get().countingPreset());
    char buf[128];
    std::snprintf(buf, sizeof(buf), "%s | %u sub | +-%d",
                  cfg.name, cfg.cbfSubdivisions, cfg.sweepRadiusTicks);
    presetLabel_->setString(buf);
}

void MainMenu::onUsePathfinded() {
    auto promoted = SimPlanner::get().usePathfindedMacro();
    if (!promoted) {
        geode::Notification::create("No pathfinded macro in memory - press F4 to solve",
                                    NotificationIcon::Warning)->show();
        return;
    }
    macro_ = *promoted;
    macroPath_.clear();
    refreshStatus();
    geode::Notification::create(SimPlanner::get().pathfindedBadge().c_str(),
                                NotificationIcon::Success)->show();
}

void MainMenu::onCyclePreset() {
    const sim::CountingPreset cur = Settings::get().countingPreset();
    const uint32_t next = (static_cast<uint32_t>(cur) + 1) % sim::kCountingPresetCount;
    Settings::get().setCountingPreset(sim::countingPresetAt(next).preset);
    refreshPresetLabel();
    geode::Notification::create(sim::countingPresetName(
                                    sim::countingPresetAt(next).preset),
                                NotificationIcon::Info)->show();
}

void MainMenu::onRenderVideo() {
    if (auto* page = RenderPage::create()) page->show();
}

void MainMenu::onOpenTpsPage() {
    if (auto* page = TpsPage::create()) page->show();
}

void MainMenu::onToggleHitborders() {
    if (!g_hitborders) g_hitborders = HitborderView::create();
    if (g_hitborders) {
        if (auto* layer = GJBaseGameLayer::get()) {
            g_hitborders->attachToLayer(layer);
            const sim::World& world = Engine::get().world();
            g_hitborders->setScene(world, nullptr, nullptr, nullptr);
        }
        g_hitborders->toggle();
    }
}

void MainMenu::onOpacityChanged(CCObject* slider) {
    if (auto* s = typeinfo_cast<geode::SliderNode*>(slider)) {
        const float opacity = std::clamp(s->getValue() / 100.0f, 0.0f, 1.0f);
        Settings::get().setHitbordersOpacity(opacity);
        if (g_hitborders) g_hitborders->setBackgroundDim(opacity);
    }
}

void MainMenu::onCountPreset() {
    Engine& e = Engine::get();
    if (!e.attached()) return;

    sim::MacroSequence m = macro_;
    if (m.events.empty()) {
        if (auto solve = SimPlanner::get().latestPathfindedMacro()) m = *solve;
    }
    // Preset propagation: startCount uses the settings-resolved options.
    SimPlanner::get().startCount(e.world(), std::move(m),
                                 Settings::get().enableDependentPairs(),
                                 Settings::get().vulkanTurbo());
}

void MainMenu::onCount(bool withPairs) {
    Engine& e = Engine::get();
    if (!e.attached()) return;

    sim::MacroSequence m = macro_;
    if (m.events.empty()) {
        m = sim::MacroSequence{};
        m.name = "live-run";
    }
    SimPlanner::get().startCount(e.world(), std::move(m), withPairs,
                                 Settings::get().vulkanTurbo());
}

void MainMenu::onSolve() {
    Engine& e = Engine::get();
    if (!e.attached()) return;
    SimPlanner::get().startSolve(e.world());
}

void MainMenu::onCenter() {
    Engine& e = Engine::get();
    if (!e.attached() || macro_.events.empty()) return;

    sim::RobustifyOptions ro;
    ro.maxShiftTicks = 4;
    sim::MacroSequence centered = sim::robustifyPlan(e.world(), macro_, ro);
    macro_ = std::move(centered);
    refreshStatus();
}

void MainMenu::onExportGdr() {
    if (macro_.events.empty()) return;
    const auto dir = geode::Mod::get()->getSaveDir();
    const auto path = dir / "fwa_export.gdr.json";
    if (sim::saveMacroAsGdr(macro_, path.string())) {
        geode::Notification::create("Exported " + path.filename().string(),
                                    geode::NotificationIcon::Success)->show();
    }
}

void MainMenu::onExportJson() {
    const sim::WindowCountReport* rep = SimPlanner::get().lastReport();
    if (!rep) return;
    const auto dir = geode::Mod::get()->getSaveDir();
    const auto path = dir / "fwa_report.json";
    std::ofstream f(path, std::ios::binary);
    if (f) f << sim::reportToJson(*rep);
    geode::Notification::create("Exported " + path.filename().string(),
                                geode::NotificationIcon::Success)->show();
}

void MainMenu::onOpenBrowser() {
    geode::createQuickPopup(
        "Load Macro",
        "Drop a macro file into the mod config folder, then press F5.\n"
        "Supported: .gdr / .slc / .xd / .re / .mhr / .echo / .zbf / .tas",
        "OK", nullptr, nullptr);
}

// ---------------------------------------------------------------------------
// Selector thunks (Geode needs concrete member functions for menus).
// ---------------------------------------------------------------------------
void MainMenu::onCountClicked(CCObject*) { onCount(false); }
void MainMenu::onCountPairsClicked(CCObject*) { onCount(true); }
void MainMenu::onSolveClicked(CCObject*) { onSolve(); }
void MainMenu::onCenterClicked(CCObject*) { onCenter(); }
void MainMenu::onExportGdrClicked(CCObject*) { onExportGdr(); }
void MainMenu::onExportJsonClicked(CCObject*) { onExportJson(); }
void MainMenu::onBrowseClicked(CCObject*) { onOpenBrowser(); }
void MainMenu::onUsePathfindedClicked(CCObject*) { onUsePathfinded(); }
void MainMenu::onCyclePresetClicked(CCObject*) { onCyclePreset(); }
void MainMenu::onToggleHitbordersClicked(CCObject*) { onToggleHitborders(); }
void MainMenu::onCountPresetClicked(CCObject*) { onCountPreset(); }
void MainMenu::onRenderVideoClicked(CCObject*) { onRenderVideo(); }
void MainMenu::onTpsPageClicked(CCObject*) { onOpenTpsPage(); }

} // namespace fwa
