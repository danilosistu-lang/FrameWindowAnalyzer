#pragma once

// Typed accessors over the Geode settings declared in mod.json.

#include <Geode/Geode.hpp>
#include <string>

#include "sim/window_counter.hpp"
#include "sim/tps.hpp"

namespace fwa {

enum class OverlayCorner { TopLeft, TopRight, BottomLeft, BottomRight };

struct Settings {
    static Settings& get();

    bool safeMode() const;
    bool autoReset() const;

    int  cbfSubdivisions() const;
    float visualFps() const;
    int  maxWindowSweep() const;

    bool enableDependentPairs() const;
    int  maxPairGapTicks() const;

    bool vulkanTurbo() const;
    int  beamWidth() const;
    int  threadCount() const;

    bool showOverlayAfterCount() const;
    OverlayCorner overlayCorner() const;

    // Counting precision preset (Fast / Standard / NaN / Ultra / Custom).
    sim::CountingPreset countingPreset() const;
    void setCountingPreset(sim::CountingPreset preset);
    // Writes the resolved preset into a WindowCountOptions (including the
    // Custom path, which reads the individual sliders).
    void applyTo(sim::WindowCountOptions& opts) const;

    // Pathfinder handoff.
    bool autoUsePathfinded() const;

    // Hitborders projection.
    bool hitbordersEnabled() const;
    float hitbordersOpacity() const;   // 0..1
    void setHitbordersEnabled(bool on);
    void setHitbordersOpacity(float opacity);
    void toggleHitborders();

    // NaN Precision.
    double nanPrecisionSigmaMs() const;

    // ---- TPS & search rate -------------------------------------------
    // Macro TPS: the rate a loaded / rescaled macro is interpreted at.
    double macroTps() const;
    void setMacroTps(double tps);
    // Bot search TPS: rate the pathfinder (and its emitted macro) runs at.
    double searchTps() const;
    void setSearchTps(double tps);
    // Built-in TPS bypass override for live replay at `searchTps`.
    bool tpsBypassEnabled() const;
    void setTpsBypassEnabled(bool on);
    // Replay mode: true = match bot search TPS, false = quantize to 240 Hz.
    bool matchBotSearchTps() const;
    void setMatchBotSearchTps(bool on);
    // Search-rate guardrails (exposed on the TPS page).
    double botPressCost() const;
    double botMinHoldMs() const;
    uint32_t maxStepsPerFrame() const;

    // Video render page.
    std::string videoResolution() const;   // "1080p" | "1440p" | "4k"
    int videoFps() const;                  // 60 | 120
    std::string videoHitbordersMode() const; // "off" | "overlay" | "full"
    bool videoUseNvenc() const;

    // Typed write-through used by the Render Video page. Geode's
    // Mod::setSettingValue<T> dispatches on SettingTypeForValueType<T>, which
    // has no matjson::Value specialization, so a generic "set any JSON" helper
    // cannot be built on it - these are the concrete types the settings use.
    void setVideoResolution(const std::string& value);   // "1080p" | "1440p" | "4k"
    void setVideoFps(int value);                         // 60 | 120
    void setVideoHitbordersMode(const std::string& value); // "off" | "overlay" | "full"


private:
    template <class T>
    T get(const char* key, T fallback) const {
        if (auto* mod = geode::Mod::get()) {
            return mod->getSettingValue<T>(key);
        }
        return fallback;
    }
};

} // namespace fwa
