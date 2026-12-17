#pragma once

// video_renderer — offscreen frame compositor + ffmpeg exporter for the
// "Render Video" page.
//
// Two layers of rendering:
//
//   1. gameplay / hitborders / HUD geometry lives behind a small
//      `drawing::Canvas`-style frame buffer (CPU, float RGBA, no GPU needed).
//      The compositor is deterministic, so frames can be unit-tested without a
//      GL context — `renderSyntheticTestFrame()` exercises exactly the pixel
//      pipeline the exporter uses, which is what the "offscreen video frame
//      compositing" self-test suite checks.
//
//   2. The encoder side shells out to ffmpeg over a pipe:
//        libx264 (CPU)  or h264_nvenc (NVIDIA hardware) at CRF 16,
//        muxing a WAV audio track when one is supplied.
//      When ffmpeg is missing (or fails to start) the renderer falls back to
//      numbered PNG frames written next to the target path, so a render is
//      never silently lost.
//
// The module is plain C++20 (no Geode, no Vulkan) so both fwacli and the mod
// can link it; the Geode render page drives it from a worker thread.

#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "sim/gdmath.hpp"
#include "sim/hitborders.hpp"
#include "sim/macro_ir.hpp"
#include "sim/window_counter.hpp"
#include "sim/world.hpp"

namespace fwa::vid {

// ---------------------------------------------------------------------------
// Configuration
// ---------------------------------------------------------------------------
enum class Resolution : uint8_t {
    HD1080 = 0,   // 1920x1080
    QHD1440,      // 2560x1440
    UHD4K         // 3840x2160
};

enum class FrameRate : uint8_t {
    Fps60 = 0,
    Fps120
};

enum class HitbordersMode : uint8_t {
    Off = 0,              // plain gameplay capture
    OverlayOnGameplay,    // hitborders drawn over the normal gameplay pass
    FullShowcase          // intro card -> gameplay+HUD -> "Hitborders" replay
};

struct RenderConfig {
    Resolution resolution = Resolution::HD1080;
    FrameRate  fps = FrameRate::Fps60;
    HitbordersMode mode = HitbordersMode::FullShowcase;

    // Output
    std::string outputPath = "framewindow_render.mp4";
    std::string audioPath;                 // optional .wav / .mp3 to mux
    bool useNvenc = false;                 // h264_nvenc instead of libx264
    int  crf = 16;
    bool preferPngFallback = false;        // force PNG sequence

    // Timing
    double macroStartSec = 0.0;
    double macroEndSec = 0.0;              // 0 = auto (from macro length)
    double introSeconds = 4.5;             // spec card
    double hitbordersTailSeconds = 6.0;    // showcase replay tail

    // Look
    float dimOpacity = 0.35f;              // hitborders background dim, 0..1
    bool showIntroCard = true;
    bool showTierTally = true;             // left 12-tier sidebar
    bool showClickCallouts = true;         // ms + Hz callouts
    bool showTopPercent = true;            // NAN COUNTER block
    bool showLiveSigma = true;             // bottom-left sigma/s
    bool showEndBreakdown = true;          // end-of-run breakdown card

    // Derived
    int width = 1920;
    int height = 1080;
    int frameRate = 60;
    double totalSeconds = 0.0;
};

// Resolves width/height/frameRate and clamps all values; returns false only for
// structurally impossible configs (zero duration).
bool finalizeConfig(RenderConfig& cfg, double macroLengthSeconds);

// ---------------------------------------------------------------------------
// Encoder probing
// ---------------------------------------------------------------------------
struct EncoderProbe {
    bool ffmpegAvailable = false;
    bool libx264Available = false;
    bool nvencAvailable = false;
    std::string ffmpegVersionLine;
};

// Runs `ffmpeg -hide_banner -version` / `-encoders` once and caches results.
const EncoderProbe& probeEncoders();

// Builds (but does not run) the ffmpeg argument vector for a render.
std::vector<std::string> buildFfmpegArgs(const RenderConfig& cfg, int width, int height);

// ---------------------------------------------------------------------------
// Frame statistics (used by tests + the render page's progress display)
// ---------------------------------------------------------------------------
struct FrameStats {
    uint64_t pixelsWritten = 0;
    uint64_t redPixels = 0;
    uint64_t bluePixels = 0;
    uint64_t greenPixels = 0;
    uint64_t whitePixels = 0;
    float    meanLuma = 0.0f;
    float    meanAlpha = 1.0f;
};

// ---------------------------------------------------------------------------
// Segment logic (FullShowcase ordering)
// ---------------------------------------------------------------------------
enum class HitbordersSegment : uint8_t {
    Intro = 0,         // 0.0 .. introSeconds  (spec card + legend)
    GameplayHud,       // gameplay with HUD overlays
    HitbordersReplay   // "Hitborders (Accurate Gaps)" legend + projection replay
};

[[nodiscard]] double introEndSeconds(const RenderConfig& cfg);
[[nodiscard]] HitbordersSegment hitbordersSegmentAt(const RenderConfig& cfg, double t);

// ---------------------------------------------------------------------------
// RenderScene — everything a frame needs, precomputed on the caller's side
// ---------------------------------------------------------------------------
struct RenderScene {
    // World + timing
    sim::World world;
    sim::MacroSequence macro;
    std::vector<sim::Vec2> trajectory;      // one sample per tick
    std::vector<sim::ClickNode> clicks;
    sim::HitborderProjection hitborders;

    // Per-input overlay data (callouts, tiers, tightest input, ...)
    sim::WindowCountReport windows;

    // NaN precision headline numbers (sigma/s, percentiles)
    double rawSigmaPerSec = 0.0;
    double nerveSigmaPerSec = 0.0;
    double topPercent = 0.0;            // "0.41%" style NAN COUNTER value
    std::string levelName;
    std::string macroName;

    // Prebuilt hitborders legend text rows (12 tiers + header).
    std::vector<std::string> legendRows;

    // Movement camera: world -> screen for the gameplay portion.
    double cameraX = 0.0, cameraY = 0.0, cameraZoom = 1.0;

    // ---- TPS readouts shown in the spec card / HUD ----------------------
    double macroTps = 240.0;    // rate the macro's steps are measured at
    double searchTps = 240.0;   // rate the bot searched at (may differ)
};

// Builds the standard synthetic showcase scene (used by the self-test and as
// the mod's fallback when no level is loaded).
RenderScene makeSyntheticShowcaseScene();

// ---------------------------------------------------------------------------
// Renderer
// ---------------------------------------------------------------------------
class VideoRenderer {
public:
    VideoRenderer();
    ~VideoRenderer();
    VideoRenderer(const VideoRenderer&) = delete;
    VideoRenderer& operator=(const VideoRenderer&) = delete;

    bool configure(const RenderConfig& cfg);
    [[nodiscard]] const RenderConfig& config() const { return cfg_; }
    [[nodiscard]] int frameWidth() const { return cfg_.width; }
    [[nodiscard]] int frameHeight() const { return cfg_.height; }

    // Renders one deterministic review frame at low resolution and reports what
    // landed on screen. `variant` perturbs the synthetic scene so successive
    // frames differ (used to prove the pipeline is live, not a blank buffer).
    FrameStats renderSyntheticTestFrame(uint32_t variant);

    // Renders a real frame at full resolution from scene geometry. Returns the
    // raw RGBA bytes (width * height * 4).
    const std::vector<uint8_t>& renderFrame(const RenderScene& scene, double t);

    // Encodes every frame of `scene` to `cfg_.outputPath` via ffmpeg, or writes
    // a PNG sequence on fallback. `onProgress` gets [0,1].
    struct RenderOutcome {
        bool ok = false;
        bool usedFfmpeg = false;
        bool usedPngFallback = false;
        bool usedNvenc = false;
        uint32_t frames = 0;
        std::string outputPath;
        std::string error;
    };
    RenderOutcome renderVideo(const RenderScene& scene,
                              const std::function<void(float)>& onProgress = {});

    [[nodiscard]] const std::vector<uint8_t>& lastFrame() const { return fb_; }

private:
    void drawProjection(const sim::HitborderProjection& proj, float alpha);
    void fillRect(int x0, int y0, int x1, int y1, uint32_t rgba);
    void drawLine(float x0, float y0, float x1, float y1, uint32_t rgba, int thickness);
    void drawBoxOutline(float cx, float cy, float w, float h, uint32_t rgba, int thickness);

    RenderConfig cfg_;
    std::vector<uint8_t> fb_;   // RGBA8
    FrameStats lastStats_;
};

// ---------------------------------------------------------------------------
// HUD helpers (pure text layout, no drawing API needed at this layer)
// ---------------------------------------------------------------------------
struct HudOverlayText {
    std::string topPercent;       // "12.34%"
    std::string nanCounterTitle;  // "NAN COUNTER"
    std::string sigmaReadout;     // "383.23 sigma/s"
    std::string tierTally[12];    // "<-12:" .. "0-1:"
    std::string clickCallout;     // "16.25ms / 62Hz"
    std::string watermark;        // "PROJECTIONS ARE STILL FAR FROM FINISHED"
    std::string legendTitle;      // "Hitborders (Accurate Gaps)"
    // TPS block for the intro spec card / HUD corner.
    std::string macroTpsLine;     // "Macro TPS: 6000 (0.1667 ms/step)"
    std::string searchTpsLine;    // "Search TPS: 240 (4.1667 ms/step)"
};

HudOverlayText buildHudText(const RenderScene& scene, double t);

// Formats one click callout: "2.6ms / 384Hz", "0.72ms / ...", "11.3ms / 88Hz".
std::string formatClickCallout(double widthMs);
// Formats the bottom-left live readout: "16.25ms / 62Hz".
std::string formatLiveReadout(double sigmaMs);
// Formats a sigma/s figure with two decimals: "383.23 sigma/s".
std::string formatSigmaPerSec(double sigmaPerSec);

// Standalone compositing probe: renders a synthetic frame at arbitrary size and
// returns its statistics. Used by the self-test and as the settings-page
// thumbnail generator.
FrameStats compositeTestFrame(int width, int height, float dimOpacity);

// ---------------------------------------------------------------------------
// ffmpeg pipe (exposed for tests)
// ---------------------------------------------------------------------------
class FfmpegPipe {
public:
    bool open(const std::vector<std::string>& args);
    bool writeFrame(const uint8_t* rgba, size_t width, size_t height);
    int  close();                      // returns the process exit code
    [[nodiscard]] bool isOpen() const { return pipe_ != nullptr; }
    [[nodiscard]] const std::string& lastError() const { return err_; }

private:
    FILE* pipe_ = nullptr;
    std::string err_;
};

} // namespace fwa::vid
