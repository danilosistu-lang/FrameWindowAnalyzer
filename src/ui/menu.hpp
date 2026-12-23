#pragma once

// F1 Geode popup menu: macro browser (auto-detecting all 8 formats), count,
// count+pairs, solve, center macro, export GDR / JSON / CSV, and toggles.

#include <Geode/Geode.hpp>

#include "simplanner.hpp"
#include "sim/macro_ir.hpp"

namespace fwa {

class MainMenu : public geode::Popup {
public:
    static MainMenu* create();
    bool init();   // Geode 5.x: Popup has init(), not setup()
    ~MainMenu() override;

    void setMacroPath(const std::string& path);
    void onCount(bool withPairs);
    void onSolve();
    void onCenter();
    void onExportGdr();
    void onExportJson();
    void onOpenBrowser();

    // Follow-up features.
    void onUsePathfinded();
    void onCyclePreset();
    void onToggleHitborders();
    void onRenderVideo();
    void onOpenTpsPage();
    void onOpacityChanged(CCObject* slider);
    void onCountPreset();          // count with the selected preset
    void refreshPresetLabel();

    // Menu selector thunks.
    void onCountClicked(CCObject*);
    void onCountPairsClicked(CCObject*);
    void onSolveClicked(CCObject*);
    void onCenterClicked(CCObject*);
    void onExportGdrClicked(CCObject*);
    void onExportJsonClicked(CCObject*);
    void onBrowseClicked(CCObject*);
    void onUsePathfindedClicked(CCObject*);
    void onCyclePresetClicked(CCObject*);
    void onToggleHitbordersClicked(CCObject*);
    void onCountPresetClicked(CCObject*);
    void onRenderVideoClicked(CCObject*);
    void onTpsPageClicked(CCObject*);

private:
    void refreshStatus();

    std::string macroPath_;
    sim::MacroSequence macro_;

    // Follow-up UI state.
    cocos2d::CCLabelBMFont* presetLabel_ = nullptr;
    cocos2d::CCLabelBMFont* sourceBadge_ = nullptr;
    SimPlanner::OnFinishedHandle finishedSub_;
};

} // namespace fwa
