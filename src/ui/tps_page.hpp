#pragma once

// "TPS & Search Rate" page (F1 menu -> TPS & Search Rate).
//
// Two halves:
//
//   * Macro TPS   — shows the loaded / pathfinded macro's detected rate, step
//                   count and duration; lets you pick a target rate from the
//                   quick presets (240 / 360 / 480 / 1000 / 2400 / 6000) or a
//                   custom value between 60 and 24000, and either rescale the
//                   macro onto that rate (timestamps preserved to sub-step
//                   precision) or keep the native raw step mapping.
//
//   * Bot Search TPS — the rate the pathfinder runs at and tags its output
//                   with, plus the built-in TPS bypass override and the replay
//                   mode selector (match bot search TPS vs quantize to 240 Hz).
//
// The page also renders the guardrail block: a high-TPS warning, the
// recommended press cost / minimum hold for the selected rate, and a conflict
// note when another TPS bypass / CBF mod is loaded.

#include <Geode/Geode.hpp>
#include <cocos2d.h>

#include <string>

#include "sim/macro_ir.hpp"

namespace fwa {

// Set by main.cpp at mod-load when a known TPS bypass / CBF mod is detected in
// the load order. The TPS page shows a conflict note when this is true.
extern bool foreignBypassDetected;

class TpsPage : public geode::Popup {
public:
    static TpsPage* create();
    bool init();   // Geode 5.x: Popup has init(), not setup()

    void refresh();          // pull state from SimPlanner / Settings / Engine

    // Macro TPS actions.
    void cycleMacroPreset();
    void applyMacroTps();            // rescale the active macro to macroTps_
    void toggleRawMapping();

    // Bot search TPS actions.
    void cycleSearchPreset();
    void toggleTpsBypass();
    void cycleReplayMode();
    void startSolveAtSearchTps();
    void startCountAtMacroTps();

    // Menu thunks.
    void onCycleMacroClicked(CCObject*);
    void onApplyMacroTpsClicked(CCObject*);
    void onRawMappingClicked(CCObject*);
    void onCycleSearchClicked(CCObject*);
    void onToggleBypassClicked(CCObject*);
    void onCycleReplayModeClicked(CCObject*);
    void onSolveClicked(CCObject*);
    void onCountClicked(CCObject*);

private:
    void rebuildLabels();
    [[nodiscard]] std::string macroSummary() const;
    [[nodiscard]] std::string guardrailText() const;
    [[nodiscard]] bool foreignBypassModLoaded() const;

    double macroTps_ = 240.0;
    double searchTps_ = 240.0;

    cocos2d::CCLabelBMFont* macroSummaryLabel_ = nullptr;
    cocos2d::CCLabelBMFont* macroTpsLabel_ = nullptr;
    cocos2d::CCLabelBMFont* searchTpsLabel_ = nullptr;
    cocos2d::CCLabelBMFont* bypassLabel_ = nullptr;
    cocos2d::CCLabelBMFont* replayModeLabel_ = nullptr;
    cocos2d::CCLabelBMFont* guardrailLabel_ = nullptr;
    cocos2d::CCLabelBMFont* statusLabel_ = nullptr;

    std::string status_ = "idle";
};

} // namespace fwa
