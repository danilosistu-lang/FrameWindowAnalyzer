#pragma once

// Render Video page (F1 menu -> "Render Video"): macro source selection,
// resolution / frame rate, hitborders mode, and the ffmpeg export.
//
// The page only collects configuration; the actual rendering runs through
// fwa::vid::VideoRenderer on a worker thread so the game never stalls. Progress
// is reported back through SimPlanner-style main-thread callbacks.

#include <Geode/Geode.hpp>
#include <cocos2d.h>

#include <string>
#include <vector>

#include "video_renderer.hpp"

namespace fwa {

// Where the rendered macro comes from.
enum class MacroSource : uint8_t {
    PathfindedInMemory = 0,   // latest pathfinder solve (no file needed)
    CurrentlyLoaded,          // the macro loaded through F1 / F5
    FileInMacrosFolder        // one of the files in the mod's macros/ dir
};

struct MacroSourceEntry {
    MacroSource kind = MacroSource::PathfindedInMemory;
    std::string displayName;      // label shown in the dropdown
    std::string path;             // empty for in-memory sources
};

class RenderPage : public geode::Popup {
public:
    static RenderPage* create();
    bool init();   // Geode 5.x: Popup has init(), not setup()

    // Populates the source dropdown from SimPlanner + the loaded macro + the
    // files found in the mod's macros/ directory.
    void refreshSources();

    void onCycleSource();
    void onCycleResolution();
    void onCycleFps();
    void onCycleHitbordersMode();
    void onStartRender();
    void onOpenFolder();

    // Menu thunks.
    void onCycleSourceClicked(CCObject*);
    void onCycleResolutionClicked(CCObject*);
    void onCycleFpsClicked(CCObject*);
    void onCycleHitbordersModeClicked(CCObject*);
    void onStartRenderClicked(CCObject*);
    void onOpenFolderClicked(CCObject*);

private:
    void rebuildLabels();
    void startRenderThread();
    [[nodiscard]] bool resolveSelectedMacro(sim::MacroSequence& out) const;
    [[nodiscard]] fwa::vid::RenderScene buildScene(const sim::MacroSequence& macro) const;

    std::vector<MacroSourceEntry> sources_;
    size_t sourceIndex_ = 0;

    fwa::vid::Resolution resolution_ = fwa::vid::Resolution::HD1080;
    fwa::vid::FrameRate fps_ = fwa::vid::FrameRate::Fps60;
    fwa::vid::HitbordersMode mode_ = fwa::vid::HitbordersMode::FullShowcase;

    cocos2d::CCLabelBMFont* sourceLabel_ = nullptr;
    cocos2d::CCLabelBMFont* resolutionLabel_ = nullptr;
    cocos2d::CCLabelBMFont* fpsLabel_ = nullptr;
    cocos2d::CCLabelBMFont* modeLabel_ = nullptr;
    cocos2d::CCLabelBMFont* progressLabel_ = nullptr;

    std::string statusText_ = "idle";
    bool rendering_ = false;
};

} // namespace fwa
