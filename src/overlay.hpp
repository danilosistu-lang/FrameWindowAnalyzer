#pragma once

// Post-count overlay: world-space draw node (trajectory, window brackets, CBF
// bars, dependent-pair arcs) + screen-space HUD summary card with the
// interactive 2D dependent pair heatmap.

#include <Geode/Geode.hpp>
#include <cocos2d.h>

#include "sim/window_counter.hpp"
#include "sim/nan_precision.hpp"

namespace fwa {

class Overlay : public cocos2d::CCNode {
public:
    static Overlay* create();
    bool init() override;

    // Attach to the running PlayLayer (auto-called after counting finishes).
    void attachToLayer(GJBaseGameLayer* layer);
    void detachFromLayer();

    void setReport(const sim::WindowCountReport* report);
    // NaN Precision results are derived from the current report + settings and
    // shown in the HUD card (sigma/s readouts + 12-tier tally).
    void setNanPrecision(const sim::NanPrecisionResult* result);
    void setVisibleLayers(bool trajectory, bool brackets, bool pairs, bool hud);

    // Cycle the heatmap through detected dependent pairs.
    void nextPair();
    void prevPair();
    void toggleHud();

    void update(float dt) override;

private:
    void rebuildWorldSpace();
    void rebuildHud();
    cocos2d::ccColor4F colorForDifficulty(sim::WindowDifficulty d) const;

    GJBaseGameLayer* layer_ = nullptr;
    cocos2d::CCDrawNode* worldNode_ = nullptr;
    cocos2d::CCNode* hudNode_ = nullptr;

    // Owned copies: SimPlanner frees its reports on the next publish, so
    // the raw pointers it hands out must never be read directly here.
    const sim::WindowCountReport* report_ = nullptr;
    const sim::NanPrecisionResult* nan_ = nullptr;
    std::vector<sim::WindowCountReport> ownedReport_;
    std::vector<sim::NanPrecisionResult> ownedNan_;

    bool showTrajectory_ = true;
    bool showBrackets_ = true;
    bool showPairs_ = true;
    bool showHud_ = true;

    size_t pairCursor_ = 0;
    float hudRefreshTimer_ = 0.0f;
};

} // namespace fwa
