#include "settings.hpp"

#include "sim/tps.hpp"

#include <algorithm>
#include <cmath>

namespace fwa {

Settings& Settings::get() {
    static Settings s;
    return s;
}

bool Settings::safeMode() const { return get<bool>("safe-mode", true); }
bool Settings::autoReset() const { return get<bool>("auto-reset", false); }

int Settings::cbfSubdivisions() const { return static_cast<int>(get<int64_t>("cbf-subdivisions", 64)); }
float Settings::visualFps() const { return static_cast<float>(get<double>("visual-fps", 240.0)); }
int Settings::maxWindowSweep() const { return static_cast<int>(get<int64_t>("max-window-sweep", 30)); }

bool Settings::enableDependentPairs() const { return get<bool>("enable-dependent-pairs", true); }
int Settings::maxPairGapTicks() const { return static_cast<int>(get<int64_t>("max-pair-gap-ticks", 180)); }

bool Settings::vulkanTurbo() const { return get<bool>("vulkan-turbo", true); }
int Settings::beamWidth() const { return static_cast<int>(get<int64_t>("beam-width", 150)); }
int Settings::threadCount() const { return static_cast<int>(get<int64_t>("thread-count", 0)); }

bool Settings::showOverlayAfterCount() const { return get<bool>("show-overlay-after-count", true); }

OverlayCorner Settings::overlayCorner() const {
    const std::string corner = get<std::string>("overlay-corner", "top-right");
    if (corner == "top-left") return OverlayCorner::TopLeft;
    if (corner == "bottom-left") return OverlayCorner::BottomLeft;
    if (corner == "bottom-right") return OverlayCorner::BottomRight;
    return OverlayCorner::TopRight;
}


sim::CountingPreset Settings::countingPreset() const {
    if (auto* mod = geode::Mod::get()) {
        const std::string key = mod->getSettingValue<std::string>("counting-preset");
        return sim::countingPresetFromKey(key);
    }
    return sim::CountingPreset::Custom;
}

void Settings::setCountingPreset(sim::CountingPreset preset) {
    if (auto* mod = geode::Mod::get()) {
        mod->setSettingValue<std::string>("counting-preset", sim::countingPresetKey(preset));
    }
}

void Settings::applyTo(sim::WindowCountOptions& opts) const {
    const sim::CountingPreset preset = countingPreset();
    if (preset == sim::CountingPreset::Custom) {
        opts.preset = sim::CountingPreset::Custom;
        opts.cbfSubdivisions = static_cast<uint32_t>(std::clamp(cbfSubdivisions(), 1, 128));
        opts.maxWindowSweep = std::clamp(maxWindowSweep(), 1, 240);
        opts.includeDependentPairs = enableDependentPairs();
        opts.maxPairGapTicks = static_cast<uint32_t>(std::max(1, maxPairGapTicks()));
        opts.useVulkan = vulkanTurbo();
        opts.dpChainOptimization = opts.includeDependentPairs;
        opts.subStepPairRefinement = opts.cbfSubdivisions >= 40;
        opts.cpuBitExactVerify = true;
    } else {
        sim::applyCountingPreset(preset, opts);
    }
    opts.visualFps = static_cast<double>(visualFps());
    opts.threadCount = static_cast<uint32_t>(std::max(0, threadCount()));
}

bool Settings::autoUsePathfinded() const { return get<bool>("auto-use-pathfinded", true); }

bool Settings::hitbordersEnabled() const { return get<bool>("hitborders-enabled", false); }
float Settings::hitbordersOpacity() const {
    const int v = static_cast<int>(get<int64_t>("hitborders-opacity", 45));
    return static_cast<float>(std::clamp(v, 0, 100)) / 100.0f;
}
void Settings::setHitbordersEnabled(bool on) {
    if (auto* mod = geode::Mod::get()) mod->setSettingValue<bool>("hitborders-enabled", on);
}
void Settings::setHitbordersOpacity(float opacity) {
    const int v = static_cast<int>(std::lround(std::clamp(opacity, 0.0f, 1.0f) * 100.0f));
    if (auto* mod = geode::Mod::get()) mod->setSettingValue<int64_t>("hitborders-opacity", v);
}
void Settings::toggleHitborders() { setHitbordersEnabled(!hitbordersEnabled()); }

double Settings::nanPrecisionSigmaMs() const { return get<double>("nan-precision-sigma", 6.5); }

std::string Settings::videoResolution() const {
    return get<std::string>("video-resolution", "1080p");
}
int Settings::videoFps() const {
    const int v = static_cast<int>(get<int64_t>("video-fps", 60));
    return v >= 120 ? 120 : 60;
}
std::string Settings::videoHitbordersMode() const {
    return get<std::string>("video-hitborders-mode", "full");
}
bool Settings::videoUseNvenc() const { return get<bool>("video-use-nvenc", false); }

void Settings::setVideoResolution(const std::string& value) {
    if (auto* mod = geode::Mod::get()) mod->setSettingValue<std::string>("video-resolution", value);
}
void Settings::setVideoFps(int value) {
    if (auto* mod = geode::Mod::get()) mod->setSettingValue<int64_t>("video-fps", value);
}
void Settings::setVideoHitbordersMode(const std::string& value) {
    if (auto* mod = geode::Mod::get()) mod->setSettingValue<std::string>("video-hitborders-mode", value);
}


// ---------------------------------------------------------------------------
// TPS & search rate
// ---------------------------------------------------------------------------
double Settings::macroTps() const {
    return sim::tps::clampTps(get<double>("macro-tps", 240.0));
}
void Settings::setMacroTps(double tps) {
    if (auto* mod = geode::Mod::get()) {
        mod->setSettingValue<double>("macro-tps", sim::tps::clampTps(tps));
    }
}
double Settings::searchTps() const {
    return sim::tps::clampTps(get<double>("bot-search-tps", 240.0));
}
void Settings::setSearchTps(double tps) {
    if (auto* mod = geode::Mod::get()) {
        mod->setSettingValue<double>("bot-search-tps", sim::tps::clampTps(tps));
    }
}
bool Settings::tpsBypassEnabled() const { return get<bool>("tps-bypass-override", false); }
void Settings::setTpsBypassEnabled(bool on) {
    if (auto* mod = geode::Mod::get()) mod->setSettingValue<bool>("tps-bypass-override", on);
}
bool Settings::matchBotSearchTps() const { return get<bool>("replay-match-bot-tps", true); }
void Settings::setMatchBotSearchTps(bool on) {
    if (auto* mod = geode::Mod::get()) mod->setSettingValue<bool>("replay-match-bot-tps", on);
}
double Settings::botPressCost() const { return get<double>("bot-press-cost", 0.0); }
double Settings::botMinHoldMs() const { return get<double>("bot-min-hold-ms", 4.0); }
uint32_t Settings::maxStepsPerFrame() const {
    const int v = static_cast<int>(get<int64_t>("tps-max-steps-per-frame", 64));
    return static_cast<uint32_t>(std::clamp(v, 1, 1024));
}

} // namespace fwa
