#pragma once

// Automated Frame Window & CBF Sub-FP Counter.
//
// For every press/release event of a macro, computes:
//   * the exact 240Hz tick window [earliestValidStep, latestValidStep] in which
//     the input may be sampled and the run still survives,
//   * the CBF sub-step window (subdividing each tick into N sub-intervals),
//   * a difficulty classification and an optimal centered timing.

#include <cstdint>
#include <functional>
#include <string_view>
#include <string>
#include <vector>

#include "sim/macro_ir.hpp"
#include "sim/cbf_model.hpp"
#include "sim/fwd.hpp"

namespace sim {

enum class WindowDifficulty : uint8_t {
    CbfOnlySubFp,    // 0 vanilla 240Hz ticks, >0 CBF sub-step width
    SubFpCbf,        // < 1.0 tick width under CBF measurement
    FramePerfect1f,  // Exactly 1 vanilla 240Hz tick
    Tight2to3f,      // 2 to 3 vanilla 240Hz ticks
    Lenient          // >= 4 vanilla 240Hz ticks
};

[[nodiscard]] const char* difficultyName(WindowDifficulty d) noexcept;

// ---------------------------------------------------------------------------
// Counting Precision Presets
// ---------------------------------------------------------------------------
enum class CountingPreset : uint8_t {
    FastPreview = 0,   // 240 Hz / 960 HzP, +-12 ticks, no pairs
    Standard,          // 240 Hz / 2,400 HzP (Syzzi CBF standard), +-24, nearby pairs
    NaNPrecision,      // 2,400 HzP, +-30, full pairs (+DP chain), GPU + CPU verify
    UltraSubFp,        // 19,200 HzP, +-36, full pairs + sub-step pair refinement
    Custom             // user-defined sliders
};

struct CountingPresetConfig {
    CountingPreset preset = CountingPreset::Standard;
    const char*    name = "Standard";
    const char*    key = "standard";            // settings / CLI key
    const char*    description = "";
    uint32_t       baseTickRate = 240;          // physics ticks per second
    uint32_t       cbfSubdivisions = 10;        // sub-steps per tick
    uint32_t       effectivePollingHz = 2400;   // tickRate * subdivisions (HzP)
    int32_t        sweepRadiusTicks = 24;       // +- sweep around each input
    bool           dependentPairSearch = false;
    uint32_t       maxPairGapTicks = 90;        // pair coupling window
    bool           dpChainOptimization = false; // Viterbi chain centering
    bool           subStepPairRefinement = false;
    bool           vulkanTurbo = true;
    bool           cpuBitExactVerify = true;
};

inline constexpr uint32_t kCountingPresetCount = 5;

[[nodiscard]] const CountingPresetConfig& countingPresetConfig(CountingPreset p) noexcept;
[[nodiscard]] const CountingPresetConfig& countingPresetAt(uint32_t index) noexcept;
[[nodiscard]] const char* countingPresetKey(CountingPreset p) noexcept;
[[nodiscard]] const char* countingPresetName(CountingPreset p) noexcept;
[[nodiscard]] CountingPreset countingPresetFromKey(std::string_view key) noexcept;


struct InputWindowResult {
    size_t           eventIndex = 0;
    uint64_t         nominalStep = 0;
    double           nominalSubStep = 0.0;
    bool             down = true;
    bool             player2 = false;
    double           playerX = 0.0;
    double           playerY = 0.0;

    // Vanilla 240Hz physics tick window
    int64_t          earliestValidStep = 0;
    int64_t          latestValidStep = 0;
    int32_t          frameWindowWidth = 0;     // 0 if CBF-only, 1 = 1f, etc.
    int32_t          slackEarlyTicks = 0;
    int32_t          slackLateTicks = 0;
    uint64_t         optimalCenterStep = 0;

    // CBF Sub-FP / Sub-Step window
    double           cbfEarliestExactTick = 0.0;
    double           cbfLatestExactTick = 0.0;
    double           cbfWidthTicks = 0.0;       // e.g., 0.421875 ticks
    double           cbfWidthVisualFrames = 0.0;// scaled by visualFps / 240.0
    double           cbfOptimalExactTick = 0.0;

    // TPS-aware window conversions. When the macro runs at macroTps the tick
    // numbers above are in 1/macroTps units; these fields express the same
    // window in absolute time and in stock 240 Hz frames.
    double           macroTps = 240.0;          // rate the steps are measured at
    double           widthMs = 0.0;             // frameWindowWidth / macroTps * 1000
    double           cbfWidthMs = 0.0;          // cbfWidthTicks / macroTps * 1000
    double           equiv240HzFrames = 0.0;    // frameWindowWidth * (240 / macroTps)
    double           cbfEquiv240HzFrames = 0.0; // cbfWidthTicks * (240 / macroTps)

    WindowDifficulty difficulty = WindowDifficulty::Lenient;
    std::vector<uint8_t> testedOffsetsMask;     // [-W, +W] survival mask
};

struct WindowCountOptions;

// Writes the preset's values into the option struct (leaves threadCount etc.).
void applyCountingPreset(CountingPreset p, WindowCountOptions& opts);
// Returns the preset whose exact configuration matches `opts`, or Custom.
[[nodiscard]] CountingPreset detectMatchingPreset(const WindowCountOptions& opts) noexcept;

// One (event, shift) candidate for the GPU prefilter. `id` is unique per
// sweep and index-parallel to the caller's candidate list.
struct GpuWindowCandidate {
    int64_t  stepA = 0;          // nominal tick of the event
    int32_t  deltaA = 0;         // tick shift under test
    int64_t  horizonTicks = 60;
    bool     down = true;
    bool     player2 = false;
    uint32_t id = 0;
};

struct GpuWindowResult {
    uint32_t id = 0;
    bool survived = false;
};

// Dependency-injected GPU prefilter. When set (and `useVulkan` is true), the
// counter classifies every (event, shift) candidate through the hook instead
// of simulating it on the CPU. The hook must return exactly one result per
// candidate, in order, and return true on success; any failure falls back to
// the plain CPU sweep. GPU survivors (and deaths adjacent to a survivor)
// are CPU-verified when `cpuBitExactVerify` is set. The hook may set
// `deviceName` so the report records which backend ran.
using GpuSweepFn = std::function<bool(
    const std::vector<GameSnapshot>& snapshots,
    const std::vector<uint8_t>& buttons,
    const std::vector<GpuWindowCandidate>& candidates,
    std::vector<GpuWindowResult>& out,
    std::string& deviceName)>;

struct WindowCountOptions {
    int32_t  maxWindowSweep = 30;      // +- ticks searched around the nominal
    uint32_t cbfSubdivisions = 64;     // sub-intervals per tick
    double   visualFps = 240.0;        // for cbfWidthVisualFrames
    bool     enableCbfRefinement = true;
    bool     autoRepairBrokenMacro = false;
    bool     includeDependentPairs = true;
    uint32_t maxPairGapTicks = 180;
    uint32_t threadCount = 0;          // 0 = hardware concurrency
    bool     useVulkan = true;
    GpuSweepFn gpuSweep;               // optional GPU prefilter (see above)
    std::string label;                 // optional report label

    // ---- Rate handling ----------------------------------------------
    // Counting sweeps run in the macro's own tick domain: a 6000 TPS macro is
    // swept in 1/6000 s steps and its widths are reported in those units plus
    // ms and 240 Hz-equivalent frames.
    double replayTps = 0.0;      // 0 = follow macro.macroTps
    bool   quantizeTo240 = false;// force the stock-240 mapping
    // Sweep radius in ticks is scaled from `maxWindowSweep` (authored at 240)
    // by tps/240 so the real-time search window stays constant.
    bool   scaleSweepWithTps = true;

    // Precision-preset plumbing (see CountingPreset above).
    CountingPreset preset = CountingPreset::Custom;
    bool     cpuBitExactVerify = true;     // verify GPU survivors bit-exactly
    bool     dpChainOptimization = false;  // Viterbi chain centering over pairs
    bool     subStepPairRefinement = false;// CBF refinement of pair boundaries
};

struct WindowCountReport {
    CountingPreset   preset = CountingPreset::Custom;
    std::string      presetName = "Custom";
    double           macroTps = 240.0;   // rate the count ran at
    int32_t          sweepTicks = 0;     // +- sweep radius actually used
    bool             quantizedTo240 = false;
    MacroFormat      sourceFormat = MacroFormat::Unknown;
    double           sourceFps = 240.0;
    double           visualFps = 240.0;
    uint32_t         cbfSubdivisions = 64;
    bool             usedVulkanTurbo = false;
    std::string      computeDeviceName;
    double           elapsedMs = 0.0;
    bool             macroCompleted = false;
    uint64_t         totalTicks = 0;

    uint32_t         totalInputs = 0;
    uint32_t         cbfOnlyCount = 0;
    uint32_t         subFpCount = 0;
    uint32_t         framePerfect1fCount = 0;
    uint32_t         tight2to3fCount = 0;
    uint32_t         lenientCount = 0;
    size_t           tightestInputIndex = 0;
    double           minCbfWidthTicks = 0.0;

    bool             chainOptimized = false;   // DP chain centering applied
    double           chainOffsetTicks = 0.0;   // mean chain delta (ticks)
    bool             subStepRefinedPairs = false;

    std::vector<InputWindowResult> inputs;
    std::vector<DependentPairInfo> pairs;
};

using ProgressCallback = std::function<void(double fraction, const std::string& stage)>;

// Main entry point. Honors opts.useVulkan through the turbo backend when
// compiled in; always CPU-verifies survivors bit-exactly.
WindowCountReport countFrameWindows(const World& world, const MacroSequence& macro,
                                    const WindowCountOptions& opts,
                                    ProgressCallback onProgress = {});

// JSON / CSV serialization for reports.
std::string reportToJson(const WindowCountReport& r);
std::string reportToCsv(const WindowCountReport& r);

} // namespace sim
