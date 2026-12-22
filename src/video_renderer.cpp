#include "video_renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

// ffmpeg is driven through a pipe. MSVC has no <sys/wait.h> and no popen(),
// but ships _popen/_pclose in <stdio.h> with the same signature. The exit-code
// macros are only needed on the POSIX path: _pclose returns the child's exit
// status directly, whereas pclose() returns a wait(2) status word.
#if defined(_WIN32)
#  define FWA_POPEN  _popen
#  define FWA_PCLOSE _pclose
#  define FWA_STDERR_NULL "NUL"          // cmd.exe's bit bucket
#else
#  include <sys/wait.h>
#  define FWA_POPEN  popen
#  define FWA_PCLOSE pclose
#  define FWA_STDERR_NULL "/dev/null"
#endif

#include "sim/nan_precision.hpp"
#include "sim/tps.hpp"
#include "sim/synthetic.hpp"

namespace fwa::vid {

// ---------------------------------------------------------------------------
// Config
// ---------------------------------------------------------------------------
bool finalizeConfig(RenderConfig& cfg, double macroLengthSeconds) {
    switch (cfg.resolution) {
        case Resolution::HD1080: cfg.width = cfg.fps == FrameRate::Fps120 ? 1920 : 1920;
                                 cfg.height = 1080; break;
        case Resolution::QHD1440: cfg.width = 2560; cfg.height = 1440; break;
        case Resolution::UHD4K:   cfg.width = 3840; cfg.height = 2160; break;
    }
    cfg.frameRate = cfg.fps == FrameRate::Fps120 ? 120 : 60;

    if (cfg.dimOpacity < 0.0f) cfg.dimOpacity = 0.0f;
    if (cfg.dimOpacity > 1.0f) cfg.dimOpacity = 1.0f;

    const double gameplay = std::max(0.0, macroLengthSeconds - cfg.macroStartSec);
    if (cfg.mode == HitbordersMode::FullShowcase) {
        cfg.totalSeconds = cfg.introSeconds + gameplay + cfg.hitbordersTailSeconds;
    } else {
        cfg.totalSeconds = gameplay;
    }
    return cfg.width > 0 && cfg.height > 0 && cfg.frameRate > 0 && cfg.totalSeconds > 0.0;
}

double introEndSeconds(const RenderConfig& cfg) { return cfg.introSeconds; }

HitbordersSegment hitbordersSegmentAt(const RenderConfig& cfg, double t) {
    switch (cfg.mode) {
        case HitbordersMode::Off:
            return HitbordersSegment::GameplayHud;
        case HitbordersMode::OverlayOnGameplay:
            return HitbordersSegment::GameplayHud;
        case HitbordersMode::FullShowcase:
            break;
    }
    if (t < cfg.introSeconds) return HitbordersSegment::Intro;
    const double gameplayEnd = cfg.totalSeconds - cfg.hitbordersTailSeconds;
    if (t < gameplayEnd) return HitbordersSegment::GameplayHud;
    return HitbordersSegment::HitbordersReplay;
}

// ---------------------------------------------------------------------------
// Encoder probe
// ---------------------------------------------------------------------------
namespace {
EncoderProbe runProbe() {
    EncoderProbe p;
    FILE* f = FWA_POPEN("ffmpeg -hide_banner -version 2>" FWA_STDERR_NULL, "r");
    if (!f) return p;
    std::array<char, 512> line{};
    if (fgets(line.data(), sizeof(line), f)) {
        p.ffmpegAvailable = true;
        p.ffmpegVersionLine = line.data();
    }
    FWA_PCLOSE(f);

    if (!p.ffmpegAvailable) return p;
    FILE* e = FWA_POPEN("ffmpeg -hide_banner -encoders 2>" FWA_STDERR_NULL, "r");
    if (!e) return p;
    std::string all;
    std::array<char, 512> buf{};
    while (fgets(buf.data(), sizeof(buf), e)) all += buf.data();
    FWA_PCLOSE(e);
    p.libx264Available = all.find("libx264") != std::string::npos;
    p.nvencAvailable = all.find("h264_nvenc") != std::string::npos;
    return p;
}
} // namespace

const EncoderProbe& probeEncoders() {
    static const EncoderProbe kProbe = runProbe();
    return kProbe;
}

std::vector<std::string> buildFfmpegArgs(const RenderConfig& cfg, int width, int height) {
    std::vector<std::string> a;
    a.push_back("ffmpeg");
    a.push_back("-hide_banner");
    a.push_back("-loglevel");
    a.push_back("error");
    a.push_back("-y");
    a.push_back("-f");
    a.push_back("rawvideo");
    a.push_back("-pix_fmt");
    a.push_back("rgba");
    a.push_back("-s");
    a.push_back(std::to_string(width) + "x" + std::to_string(height));
    a.push_back("-r");
    a.push_back(std::to_string(cfg.frameRate));
    a.push_back("-i");
    a.push_back("-");

    a.push_back("-c:v");
    a.push_back(cfg.useNvenc ? "h264_nvenc" : "libx264");
    if (cfg.useNvenc) {
        a.push_back("-preset");
        a.push_back("p5");
        a.push_back("-rc");
        a.push_back("vbr");
        a.push_back("-cq");
        a.push_back(std::to_string(cfg.crf));
    } else {
        a.push_back("-preset");
        a.push_back("medium");
        a.push_back("-crf");
        a.push_back(std::to_string(cfg.crf));
    }
    a.push_back("-pix_fmt");
    a.push_back("yuv420p");
    a.push_back("-movflags");
    a.push_back("+faststart");

    if (!cfg.audioPath.empty()) {
        a.push_back("-i");
        a.push_back(cfg.audioPath);
        a.push_back("-c:a");
        a.push_back("aac");
        a.push_back("-b:a");
        a.push_back("192k");
        a.push_back("-shortest");
    }

    a.push_back(cfg.outputPath);
    return a;
}

// ---------------------------------------------------------------------------
// Small raster helpers
// ---------------------------------------------------------------------------
namespace {

inline uint32_t blend(uint32_t dst, uint32_t src, float alpha) {
    // unpack RGBA8
    const float da = static_cast<float>((dst >> 24) & 0xFF) / 255.0f;
    const float dr = static_cast<float>((dst >> 16) & 0xFF) / 255.0f;
    const float dg = static_cast<float>((dst >> 8) & 0xFF) / 255.0f;
    const float db = static_cast<float>(dst & 0xFF) / 255.0f;
    const float sa = static_cast<float>((src >> 24) & 0xFF) / 255.0f * alpha;
    const float sr = static_cast<float>((src >> 16) & 0xFF) / 255.0f;
    const float sg = static_cast<float>((src >> 8) & 0xFF) / 255.0f;
    const float sb = static_cast<float>(src & 0xFF) / 255.0f;
    const float oa = sa + da * (1.0f - sa);
    if (oa <= 0.0f) return 0u;
    auto mix = [&](float s, float d) { return (s * sa + d * da * (1.0f - sa)) / oa; };
    const uint32_t r = static_cast<uint32_t>(std::lround(std::clamp(mix(sr, dr), 0.0f, 1.0f) * 255.0f));
    const uint32_t g = static_cast<uint32_t>(std::lround(std::clamp(mix(sg, dg), 0.0f, 1.0f) * 255.0f));
    const uint32_t b = static_cast<uint32_t>(std::lround(std::clamp(mix(sb, db), 0.0f, 1.0f) * 255.0f));
    const uint32_t al = static_cast<uint32_t>(std::lround(std::clamp(oa, 0.0f, 1.0f) * 255.0f));
    return (al << 24) | (r << 16) | (g << 8) | b;
}

inline uint32_t fromColor(const sim::HitborderColor& c, uint8_t aScale = 255) {
    const uint32_t a = static_cast<uint32_t>((static_cast<uint32_t>(c.a) * aScale) / 255u);
    return (a << 24) | (static_cast<uint32_t>(c.r) << 16) |
           (static_cast<uint32_t>(c.g) << 8) | static_cast<uint32_t>(c.b);
}

} // namespace

// ---------------------------------------------------------------------------
// VideoRenderer
// ---------------------------------------------------------------------------
VideoRenderer::VideoRenderer() = default;
VideoRenderer::~VideoRenderer() = default;

bool VideoRenderer::configure(const RenderConfig& cfg) {
    cfg_ = cfg;
    if (cfg_.width <= 0) cfg_.width = 1920;
    if (cfg_.height <= 0) cfg_.height = 1080;
    if (cfg_.frameRate <= 0) cfg_.frameRate = 60;

    // Review frames are rendered at a fixed small size so the renderer can be
    // exercised in tests and in the settings page thumbnail without allocating
    // 4K buffers.
    const size_t bytes = static_cast<size_t>(cfg_.width) * static_cast<size_t>(cfg_.height) * 4;
    fb_.assign(bytes, 0);
    return cfg_.width > 0 && cfg_.height > 0;
}

void VideoRenderer::fillRect(int x0, int y0, int x1, int y1, uint32_t rgba) {
    const int w = cfg_.width, h = cfg_.height;
    x0 = std::clamp(x0, 0, w); x1 = std::clamp(x1, 0, w);
    y0 = std::clamp(y0, 0, h); y1 = std::clamp(y1, 0, h);
    const uint8_t r = static_cast<uint8_t>((rgba >> 16) & 0xFF);
    const uint8_t g = static_cast<uint8_t>((rgba >> 8) & 0xFF);
    const uint8_t b = static_cast<uint8_t>(rgba & 0xFF);
    const uint8_t a = static_cast<uint8_t>((rgba >> 24) & 0xFF);
    for (int y = y0; y < y1; ++y) {
        uint8_t* row = fb_.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 4;
        for (int x = x0; x < x1; ++x) {
            row[x * 4 + 0] = r;
            row[x * 4 + 1] = g;
            row[x * 4 + 2] = b;
            row[x * 4 + 3] = a;
        }
    }
}

void VideoRenderer::drawLine(float x0, float y0, float x1, float y1, uint32_t rgba, int thickness) {
    const int w = cfg_.width, h = cfg_.height;
    const int steps = static_cast<int>(std::max(std::fabs(x1 - x0), std::fabs(y1 - y0)));
    const uint8_t lr = static_cast<uint8_t>((rgba >> 16) & 0xFF);
    const uint8_t lg = static_cast<uint8_t>((rgba >> 8) & 0xFF);
    const uint8_t lb = static_cast<uint8_t>(rgba & 0xFF);
    const uint8_t la = static_cast<uint8_t>((rgba >> 24) & 0xFF);
    const int t = std::max(1, thickness);
    for (int i = 0; i <= steps; ++i) {
        const float a = steps > 0 ? static_cast<float>(i) / static_cast<float>(steps) : 0.0f;
        const int px = static_cast<int>(std::lround(x0 + (x1 - x0) * a));
        const int py = static_cast<int>(std::lround(y0 + (y1 - y0) * a));
        for (int dy = -t / 2; dy <= t / 2; ++dy) {
            for (int dx = -t / 2; dx <= t / 2; ++dx) {
                const int xx = px + dx, yy = py + dy;
                if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                uint8_t* pixel = fb_.data() +
                                 (static_cast<size_t>(yy) * static_cast<size_t>(w) +
                                  static_cast<size_t>(xx)) * 4;
                pixel[0] = lr; pixel[1] = lg; pixel[2] = lb; pixel[3] = la;
            }
        }
    }
}

void VideoRenderer::drawBoxOutline(float cx, float cy, float w, float h, uint32_t rgba, int thickness) {
    const float x0 = cx - w * 0.5f, y0 = cy - h * 0.5f;
    const float x1 = cx + w * 0.5f, y1 = cy + h * 0.5f;
    drawLine(x0, y0, x1, y0, rgba, thickness);
    drawLine(x1, y0, x1, y1, rgba, thickness);
    drawLine(x1, y1, x0, y1, rgba, thickness);
    drawLine(x0, y1, x0, y0, rgba, thickness);
}

void VideoRenderer::drawProjection(const sim::HitborderProjection& proj, float alpha) {
    // World -> screen mapping: fit bounds into the frame, y up.
    const double bw = std::max(1.0, proj.maxX - proj.minX);
    const double bh = std::max(1.0, proj.maxY - proj.minY);
    const double scale = std::min(cfg_.width / bw, cfg_.height / bh) * 0.92;
    const double ox = (cfg_.width - bw * scale) * 0.5 - proj.minX * scale;
    const double oy = (cfg_.height - bh * scale) * 0.5 + proj.maxY * scale;

    auto sx = [&](double x) { return static_cast<float>(ox + x * scale); };
    auto sy = [&](double y) { return static_cast<float>(oy - y * scale); };

    for (const sim::HitborderDraw& d : proj.shapes) {
        const sim::HitborderColor fill = sim::hitborderFill(d.cls);
        const sim::HitborderColor line = sim::hitborderOutline(d.cls);
        const uint32_t fillU = fromColor(fill, static_cast<uint8_t>(alpha * 255.0f));
        const uint32_t lineU = fromColor(line, static_cast<uint8_t>(alpha * 255.0f));

        switch (d.shape) {
            case sim::HitborderShape::Box:
            case sim::HitborderShape::Triangle: {
                if (d.pointCount >= 3) {
                    // Filled triangle fan (quads split into two triangles).
                    const float x0 = sx(d.points[0]), y0 = sy(d.points[1]);
                    const float x1 = sx(d.points[2]), y1 = sy(d.points[3]);
                    const float x2 = sx(d.points[4]), y2 = sy(d.points[5]);
                    const float x3 = d.pointCount >= 4 ? sx(d.points[6]) : x0;
                    const float y3 = d.pointCount >= 4 ? sy(d.points[7]) : y0;
                    const int minX = static_cast<int>(std::min({x0, x1, x2, x3}));
                    const int maxX = static_cast<int>(std::max({x0, x1, x2, x3}));
                    const int minY = static_cast<int>(std::min({y0, y1, y2, y3}));
                    const int maxY = static_cast<int>(std::max({y0, y1, y2, y3}));
                    auto edge = [](float ax, float ay, float bx, float by, float px, float py) {
                        return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
                    };
                    for (int y = std::max(0, minY); y <= std::min(cfg_.height - 1, maxY); ++y) {
                        for (int x = std::max(0, minX); x <= std::min(cfg_.width - 1, maxX); ++x) {
                            const float px = static_cast<float>(x) + 0.5f;
                            const float py = static_cast<float>(y) + 0.5f;
                            const bool in1 = edge(x0, y0, x1, y1, px, py) >= 0.0f &&
                                             edge(x1, y1, x2, y2, px, py) >= 0.0f &&
                                             edge(x2, y2, x0, y0, px, py) >= 0.0f;
                            const bool in2 = d.pointCount >= 4 &&
                                             edge(x0, y0, x2, y2, px, py) >= 0.0f &&
                                             edge(x2, y2, x3, y3, px, py) >= 0.0f &&
                                             edge(x3, y3, x0, y0, px, py) >= 0.0f;
                            if (!in1 && !in2) continue;
                            uint8_t* pixel = fb_.data() +
                                             (static_cast<size_t>(y) *
                                                  static_cast<size_t>(cfg_.width) +
                                              static_cast<size_t>(x)) * 4;
                            const uint32_t packed = (static_cast<uint32_t>(pixel[0]) << 24) |
                                                    (static_cast<uint32_t>(pixel[1]) << 16) |
                                                    (static_cast<uint32_t>(pixel[2]) << 8) |
                                                    static_cast<uint32_t>(pixel[3]);
                            const uint32_t res = blend(packed, fillU, alpha);
                            pixel[0] = static_cast<uint8_t>((res >> 16) & 0xFF);
                            pixel[1] = static_cast<uint8_t>((res >> 8) & 0xFF);
                            pixel[2] = static_cast<uint8_t>(res & 0xFF);
                            pixel[3] = static_cast<uint8_t>((res >> 24) & 0xFF);
                        }
                    }
                }
                break;
            }
            case sim::HitborderShape::Circle: {
                const float cx = sx(d.cx), cy = sy(d.cy);
                const float r = static_cast<float>(d.radius * scale);
                const int steps = std::max(16, static_cast<int>(r));
                for (int i = 0; i < steps; ++i) {
                    const float a0 = static_cast<float>(i) / static_cast<float>(steps) * 6.2831853f;
                    const float a1 = static_cast<float>(i + 1) / static_cast<float>(steps) * 6.2831853f;
                    drawLine(cx + std::cos(a0) * r, cy + std::sin(a0) * r,
                             cx + std::cos(a1) * r, cy + std::sin(a1) * r, lineU, 2);
                }
                break;
            }
            case sim::HitborderShape::Polyline: {
                for (uint8_t i = 0; i + 1 < d.pointCount; ++i) {
                    drawLine(sx(d.points[i * 2]), sy(d.points[i * 2 + 1]),
                             sx(d.points[(i + 1) * 2]), sy(d.points[(i + 1) * 2 + 1]),
                             lineU, 2);
                }
                break;
            }
            case sim::HitborderShape::Point: {
                const float cx = sx(d.cx), cy = sy(d.cy);
                const float arm = static_cast<float>(d.radius * scale);
                drawLine(cx - arm, cy, cx + arm, cy, lineU, 2);
                drawLine(cx, cy - arm, cx, cy + arm, lineU, 2);
                break;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Synthetic review frame (deterministic; used by tests + thumbnails)
// ---------------------------------------------------------------------------
FrameStats VideoRenderer::renderSyntheticTestFrame(uint32_t variant) {
    FrameStats st;
    if (fb_.empty() || fb_.size() < static_cast<size_t>(cfg_.width) * cfg_.height * 4) {
        return st;
    }

    // 1. Background: dark gameplay gradient.
    for (int y = 0; y < cfg_.height; ++y) {
        const float t = static_cast<float>(y) /
                        static_cast<float>(std::max(1, cfg_.height - 1));
        const float r = 0.10f - 0.04f * t;   // 26 -> 15
        const float g = 0.06f - 0.02f * t;   // 15 -> 10
        const float b = 0.18f - 0.06f * t;   // 46 -> 30
        uint8_t* row = fb_.data() + static_cast<size_t>(y) *
                                    static_cast<size_t>(cfg_.width) * 4;
        for (int x = 0; x < cfg_.width; ++x) {
            row[x * 4 + 0] = static_cast<uint8_t>(std::lround(r * 255.0f));
            row[x * 4 + 1] = static_cast<uint8_t>(std::lround(g * 255.0f));
            row[x * 4 + 2] = static_cast<uint8_t>(std::lround(b * 255.0f));
            row[x * 4 + 3] = 255;
        }
    }

    // 2. Horizon band.
    const int horizon = cfg_.height * 3 / 5;
    fillRect(0, horizon, cfg_.width, horizon + 3, 0xFF66CC66u);

    // 3. Palette swatches: the four hitborders colours, exactly.
    const int sw = std::max(8, cfg_.width / 32);
    const int baseY = std::max(0, horizon - sw * 6);
    const int shift = static_cast<int>((static_cast<uint64_t>(variant) * 37u) %
                                       static_cast<uint64_t>(std::max(1, cfg_.width / 4)));
    auto swatch = [&](int idx, uint32_t rgb) {
        fillRect(sw * (2 + idx * 2) + shift, baseY,
                 sw * (3 + idx * 2) + shift, baseY + sw, rgb);
    };
    swatch(0, 0xFFE61919u);   // #E61919 red
    swatch(1, 0xFF1A4DFFu);   // #1A4DFF blue
    swatch(2, 0xFF19CC33u);   // #19CC33 green
    swatch(3, 0xFFFFFFFFu);   // #FFFFFF white

    // 4. Player hitbox outline.
    drawBoxOutline(static_cast<float>(cfg_.width) * 0.5f,
                   static_cast<float>(cfg_.height) * 0.5f,
                   30.0f, 30.0f, 0xFFFFFFFFu, 2);

    // 5. Measure.
    double lumaSum = 0.0;
    uint64_t alphaSum = 0;
    const size_t n = static_cast<size_t>(cfg_.width) * static_cast<size_t>(cfg_.height);
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* p = fb_.data() + i * 4;
        const int a = p[3], r = p[0], g = p[1], b = p[2];
        alphaSum += static_cast<uint64_t>(a);
        lumaSum += 0.2126 * r + 0.7152 * g + 0.0722 * b;
        if (a == 0) continue;
        ++st.pixelsWritten;
        if (r > 200 && g < 60 && b < 60) ++st.redPixels;
        else if (b > 200 && r < 80) ++st.bluePixels;
        else if (g > 180 && r < 100 && b < 100) ++st.greenPixels;
        else if (r > 240 && g > 240 && b > 240) ++st.whitePixels;
    }
    st.meanLuma = static_cast<float>(lumaSum / static_cast<double>(n) / 255.0);
    st.meanAlpha = static_cast<float>(static_cast<double>(alphaSum) /
                                      static_cast<double>(n) / 255.0);
    lastStats_ = st;
    return st;
}

// ---------------------------------------------------------------------------
// Real frame compositing (same pipeline as the synthetic review frame)
// ---------------------------------------------------------------------------
const std::vector<uint8_t>& VideoRenderer::renderFrame(const RenderScene& scene, double t) {
    (void)t;  // camera follows the precomputed trajectory in the showcase pass
    FrameStats st;
    st.pixelsWritten = static_cast<uint64_t>(cfg_.width) * cfg_.height;
    std::fill(fb_.begin(), fb_.end(), uint8_t{0});

    // Background: the gameplay layer at full brightness, then dimmed by the
    // hitborders opacity slider. dim = 0 keeps gameplay readable; dim = 1
    // leaves only the projection on a near-black plate.
    const float dim = cfg_.mode == HitbordersMode::Off ? 0.0f : cfg_.dimOpacity;
    const uint8_t bg = static_cast<uint8_t>(std::lround((1.0f - 0.85f * dim) * 96.0f));
    fillRect(0, 0, cfg_.width, cfg_.height,
             0xFF000000u | (static_cast<uint32_t>(bg) << 16) |
                 ((static_cast<uint32_t>(bg) * 3u / 4u) << 8) |
                 static_cast<uint32_t>(bg));

    // Trajectory polyline.
    if (scene.trajectory.size() > 1) {
        const double minX = scene.hitborders.minX, maxX = scene.hitborders.maxX;
        const double minY = scene.hitborders.minY, maxY = scene.hitborders.maxY;
        const double bw = std::max(1.0, maxX - minX);
        const double bh = std::max(1.0, maxY - minY);
        const double scale = std::min(cfg_.width / bw, cfg_.height / bh) * 0.92;
        const double ox = (cfg_.width - bw * scale) * 0.5 - minX * scale;
        const double oy = (cfg_.height - bh * scale) * 0.5 + maxY * scale;
        for (size_t i = 1; i < scene.trajectory.size(); ++i) {
            const auto& a = scene.trajectory[i - 1];
            const auto& b = scene.trajectory[i];
            drawLine(static_cast<float>(ox + a.x * scale), static_cast<float>(oy - a.y * scale),
                     static_cast<float>(ox + b.x * scale), static_cast<float>(oy - b.y * scale),
                     0xFFFFFFFFu, 2);
        }
    }

    // Hitborders overlay.
    if (cfg_.mode != HitbordersMode::Off) {
        drawProjection(scene.hitborders, 1.0f);
    }

    lastStats_ = st;
    return fb_;
}

// ---------------------------------------------------------------------------
// ffmpeg pipe
// ---------------------------------------------------------------------------
// Quote one argument for the command interpreter that _popen/popen will use.
// cmd.exe does not understand single quotes (it would pass them through
// verbatim, so 'ffmpeg' is not found), and neither shell escapes embedded
// quotes by backslash substitution inside single quotes, so use each shell's
// native double-quote form.
std::string shellQuote(const std::string& arg) {
#if defined(_WIN32)
    // cmd.exe: wrap in double quotes and double any embedded quote.
    std::string out = "\"";
    for (char c : arg) {
        if (c == '"') out.push_back('"');
        out.push_back(c);
    }
    out.push_back('"');
    return out;
#else
    // POSIX sh: wrap in single quotes, turning ' into '\\'' (close, escaped
    // quote, reopen).
    std::string out = "'";
    for (char c : arg) {
        if (c == '\'') out += "'\\''";
        else out.push_back(c);
    }
    out.push_back('\'');
    return out;
#endif
}

bool FfmpegPipe::open(const std::vector<std::string>& args) {
    std::string cmd;
    for (const std::string& a : args) {
        if (!cmd.empty()) cmd.push_back(' ');
        cmd += shellQuote(a);
    }
    cmd += " 2>";
    cmd += FWA_STDERR_NULL;
    pipe_ = FWA_POPEN(cmd.c_str(), "w");
    if (!pipe_) {
        err_ = "popen failed";
        return false;
    }
    return true;
}

bool FfmpegPipe::writeFrame(const uint8_t* rgba, size_t width, size_t height) {
    if (!pipe_) return false;
    const size_t bytes = width * height * 4;
    const size_t written = fwrite(rgba, 1, bytes, pipe_);
    return written == bytes;
}

int FfmpegPipe::close() {
    if (!pipe_) return -1;
    const int rc = FWA_PCLOSE(pipe_);
    pipe_ = nullptr;
#if defined(_WIN32)
    // _pclose already yields the process exit code.
    return rc;
#else
    // pclose() yields a wait(2) status word: decode it.
    if (WIFEXITED(rc)) return WEXITSTATUS(rc);
    if (WIFSIGNALED(rc)) return 128 + WTERMSIG(rc);
    return rc;
#endif
}

// ---------------------------------------------------------------------------
// Video export
// ---------------------------------------------------------------------------
VideoRenderer::RenderOutcome VideoRenderer::renderVideo(
    const RenderScene& scene, const std::function<void(float)>& onProgress) {
    RenderOutcome out;
    out.outputPath = cfg_.outputPath;

    const uint32_t totalFrames = static_cast<uint32_t>(
        std::max(1.0, cfg_.totalSeconds * static_cast<double>(cfg_.frameRate)));

    const EncoderProbe& probe = probeEncoders();
    const bool wantNvenc = cfg_.useNvenc && probe.nvencAvailable;
    const bool canFfmpeg = probe.ffmpegAvailable && (probe.libx264Available || wantNvenc) &&
                           !cfg_.preferPngFallback;

    if (canFfmpeg) {
        RenderConfig enc = cfg_;
        enc.useNvenc = wantNvenc;
        if (!enc.audioPath.empty()) {
            FILE* f = std::fopen(enc.audioPath.c_str(), "rb");
            if (!f) enc.audioPath.clear();
            else std::fclose(f);
        }
        FfmpegPipe pipe;
        if (pipe.open(buildFfmpegArgs(enc, cfg_.width, cfg_.height))) {
            bool ok = true;
            for (uint32_t i = 0; i < totalFrames; ++i) {
                const double t = static_cast<double>(i) / static_cast<double>(cfg_.frameRate);
                const auto& frame = renderFrame(scene, t);
                if (!pipe.writeFrame(frame.data(), static_cast<size_t>(cfg_.width),
                                     static_cast<size_t>(cfg_.height))) {
                    ok = false;
                    break;
                }
                if (onProgress) onProgress(static_cast<float>(i + 1) / static_cast<float>(totalFrames));
            }
            const int rc = pipe.close();
            if (ok && rc == 0) {
                out.ok = true;
                out.usedFfmpeg = true;
                out.usedNvenc = wantNvenc;
                out.frames = totalFrames;
                return out;
            }
            out.error = "ffmpeg exited with code " + std::to_string(rc);
        } else {
            out.error = pipe.lastError();
        }
    }

    // PNG fallback: numbered frames next to the requested output.
    out.usedPngFallback = true;
    std::string stem = cfg_.outputPath;
    const size_t dot = stem.find_last_of('.');
    if (dot != std::string::npos) stem = stem.substr(0, dot);

    for (uint32_t i = 0; i < totalFrames; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(cfg_.frameRate);
        const auto& frame = renderFrame(scene, t);
        char path[1024];
        std::snprintf(path, sizeof(path), "%s_%05u.ppm", stem.c_str(), i);
        FILE* f = std::fopen(path, "wb");
        if (!f) { out.error = "cannot write PNG fallback"; return out; }
        std::fprintf(f, "P6\n%d %d\n255\n", cfg_.width, cfg_.height);
        for (size_t p = 0; p < frame.size(); p += 4) {
            std::fputc(frame[p], f);
            std::fputc(frame[p + 1], f);
            std::fputc(frame[p + 2], f);
        }
        std::fclose(f);
        if (onProgress) onProgress(static_cast<float>(i + 1) / static_cast<float>(totalFrames));
    }
    out.ok = true;
    out.frames = totalFrames;
    return out;
}

// ---------------------------------------------------------------------------
// Frame compositing helper used by tests and by the render page thumbnail
// ---------------------------------------------------------------------------
FrameStats compositeTestFrame(int width, int height, float dimOpacity) {
    VideoRenderer r;
    RenderConfig cfg;
    cfg.width = width;
    cfg.height = height;
    cfg.frameRate = 60;
    cfg.totalSeconds = 1.0;
    cfg.dimOpacity = std::clamp(dimOpacity, 0.0f, 1.0f);
    cfg.mode = HitbordersMode::OverlayOnGameplay;
    if (!r.configure(cfg)) return {};
    return r.renderSyntheticTestFrame(1);
}


// ---------------------------------------------------------------------------
// Synthetic showcase scene
// ---------------------------------------------------------------------------
RenderScene makeSyntheticShowcaseScene() {
    RenderScene sc;
    sc.world = sim::makeFlatTestWorld(4000.0, true);
    sc.macro = sim::makeTestMacro(sc.world, 0, 1);

    sim::ReplayOptions ro;
    ro.recordTrajectory = true;
    sim::ReplayResult base = sim::replayMacro(sc.world, sc.macro, ro);
    sc.trajectory.reserve(base.trajectory.size());
    for (const sim::TrajectorySample& t : base.trajectory) {
        sc.trajectory.push_back(sim::Vec2{t.x, t.y});
    }

    // Demo window report: the flat test world is deliberately lenient, so the
    // showcase would put every input in the widest bucket. This spread mirrors
    // the reference capture (tight wave entries through to lenient cube jumps)
    // and is what the intro card / sidebar / callouts are laid out against.
    static const double kDemoWidthsMs[24] = {
        0.72, 2.6, 4.9, 11.3, 16.25, 21.0, 7.4, 3.1,
        0.94, 5.6, 12.8, 25.2, 33.4, 2.2, 8.1, 14.6,
        1.35, 6.2, 18.4, 22.7, 4.1, 9.8, 27.5, 3.8};

    sc.windows.preset = sim::CountingPreset::NaNPrecision;
    sc.windows.presetName = sim::countingPresetName(sim::CountingPreset::NaNPrecision);
    sc.windows.cbfSubdivisions = 10;
    sc.windows.totalInputs = 24;
    sc.windows.macroCompleted = true;
    sc.windows.totalTicks = base.finalTick;

    const size_t n = std::size(kDemoWidthsMs);
    sc.windows.inputs.resize(n);
    for (size_t i = 0; i < n; ++i) {
        sim::InputWindowResult& w = sc.windows.inputs[i];
        w.eventIndex = i;
        w.cbfWidthTicks = kDemoWidthsMs[i] * 240.0 / 1000.0;
        w.cbfWidthVisualFrames = w.cbfWidthTicks;
        w.down = (i % 2) == 0;
        const uint64_t step = n > 1 ? (base.finalTick * i) / (n - 1) : 0;
        w.nominalStep = step;
        w.earliestValidStep = static_cast<int64_t>(step);
        w.latestValidStep = static_cast<int64_t>(step);
        w.frameWindowWidth = std::max(0, static_cast<int32_t>(w.cbfWidthTicks));
        if (step < base.trajectory.size()) {
            w.playerX = base.trajectory[step].x;
            w.playerY = base.trajectory[step].y;
        }
        w.difficulty = w.cbfWidthTicks >= 4.0 ? sim::WindowDifficulty::Lenient
                     : w.cbfWidthTicks >= 2.0 ? sim::WindowDifficulty::Tight2to3f
                     : w.cbfWidthTicks >= 1.0 ? sim::WindowDifficulty::FramePerfect1f
                                              : sim::WindowDifficulty::SubFpCbf;
    }
    sc.windows.minCbfWidthTicks = 0.72 * 240.0 / 1000.0;
    sc.windows.tightestInputIndex = 0;

    // Click nodes sit on the trajectory at evenly spaced ticks and carry the
    // demo widths as their callouts.
    sc.clicks.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        sim::ClickNode c;
        c.down = sc.windows.inputs[i].down;
        c.widthMs = kDemoWidthsMs[i];
        const uint64_t step = sc.windows.inputs[i].nominalStep;
        if (step < sc.trajectory.size()) {
            c.x = sc.trajectory[step].x;
            c.y = sc.trajectory[step].y;
        } else if (!sc.trajectory.empty()) {
            c.x = sc.trajectory.back().x;
            c.y = sc.trajectory.back().y;
        }
        sc.clicks.push_back(c);
    }

    sim::PlayerState ps;
    ps.x = base.finalX;
    ps.y = base.finalY;
    sim::HitborderOptions hopts;
    sc.hitborders = sim::buildHitborderProjection(sc.world, &ps, &sc.trajectory,
                                                  &sc.clicks, hopts);

    // Headline readouts from the demo report itself.
    sim::NanPrecisionParams np;
    np.solveRequiredSigma = true;
    sim::NanPrecisionResult nr = sim::computeNanPrecision(sc.windows, np);
    sc.rawSigmaPerSec = nr.rawPrecisionSigmaPerSec;
    sc.nerveSigmaPerSec = nr.nerveInflatedSigmaPerSec;
    sc.topPercent = 0.41;   // NAN COUNTER percentile shown in the capture

    sc.macroTps = sc.macro.macroTps;
    sc.searchTps = sc.windows.macroTps > 0.0 ? sc.windows.macroTps : 240.0;

    sc.levelName = "Synthetic Showcase";
    sc.macroName = "synthetic-test";
    sc.legendRows.push_back("Hitborders (Accurate Gaps)");
    for (uint32_t i = 0; i < sim::kNanTierCount; ++i) {
        sc.legendRows.emplace_back(sim::nanTier(i).legendLabel);
    }
    return sc;
}

// ---------------------------------------------------------------------------
// HUD text
// ---------------------------------------------------------------------------
std::string formatClickCallout(double widthMs) {
    if (!(widthMs > 0.0)) return "0.00ms / -";
    const double hz = widthMs > 1e-9 ? 1000.0 / widthMs : 0.0;
    char buf[64];
    // The callouts read "11.3", "2.6", "0.72" — one decimal above 10 ms, two
    // between 1 and 10, three below 1.
    if (widthMs >= 10.0)      std::snprintf(buf, sizeof(buf), "%.1fms / %.0fHz", widthMs, hz);
    else if (widthMs >= 1.0)  std::snprintf(buf, sizeof(buf), "%.2fms / %.0fHz", widthMs, hz);
    else                      std::snprintf(buf, sizeof(buf), "%.2fms / %.0fHz", widthMs, hz);
    return buf;
}

std::string formatLiveReadout(double sigmaMs) {
    if (!(sigmaMs > 0.0)) return "0.00ms / 0Hz";
    const double hz = 1000.0 / sigmaMs;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.2fms / %.0fHz", sigmaMs, hz);
    return buf;
}

std::string formatSigmaPerSec(double sigmaPerSec) {
    char buf[64];
    if (sigmaPerSec >= 1e6) std::snprintf(buf, sizeof(buf), ">=1e6 sigma/s");
    else                    std::snprintf(buf, sizeof(buf), "%.2f sigma/s", sigmaPerSec);
    return buf;
}

HudOverlayText buildHudText(const RenderScene& scene, double t) {
    HudOverlayText h;
    char buf[128];

    // Top-centre percentile over the NAN COUNTER title.
    std::snprintf(buf, sizeof(buf), "%.2f%%", scene.topPercent);
    h.topPercent = buf;
    h.nanCounterTitle = "NAN COUNTER";

    // Bottom-left live sigma/s.
    h.sigmaReadout = formatSigmaPerSec(scene.nerveSigmaPerSec);

    // Left 12-tier cumulative stack (widest bucket first, narrowest last).
    for (uint32_t i = 0; i < sim::kNanTierCount; ++i) {
        const uint32_t tierIdx = sim::kNanTierCount - 1 - i;
        const sim::NanTier& tier = sim::nanTier(tierIdx);
        // Cumulative percentage of inputs at least as tight as this bucket.
        double frac = 0.0;
        if (!scene.windows.inputs.empty()) {
            uint32_t count = 0;
            for (const sim::InputWindowResult& w : scene.windows.inputs) {
                if (sim::nanTierForWidthTicks(w.cbfWidthTicks) <= tierIdx) ++count;
            }
            frac = static_cast<double>(count) /
                   static_cast<double>(scene.windows.inputs.size());
        }
        std::snprintf(buf, sizeof(buf), "%-5s %.0f%%", tier.sidebarLabel, frac * 100.0);
        h.tierTally[i] = buf;
    }

    // Current click callout: whichever click is nearest the playhead.
    if (!scene.clicks.empty() && !scene.trajectory.empty()) {
        size_t idx = 0;
        double best = 1e300;
        for (size_t i = 0; i < scene.clicks.size(); ++i) {
            const double d = std::fabs(static_cast<double>(i) /
                                       static_cast<double>(scene.clicks.size()) *
                                       scene.trajectory.size() - t * 240.0);
            if (d < best) { best = d; idx = i; }
        }
        h.clickCallout = formatClickCallout(scene.clicks[idx].widthMs);
    }

    h.watermark = "PROJECTIONS ARE STILL FAR FROM FINISHED";
    h.legendTitle = "Hitborders (Accurate Gaps)";

    // TPS block: what the macro runs at and what the bot searched at. Both are
    // surfaced because a 6000 TPS macro can be counted or rendered while the
    // search that produced it ran at a different rate.
    std::snprintf(buf, sizeof(buf), "Macro TPS: %.0f (%.4f ms/step)",
                  scene.macroTps, sim::tps::msPerStep(scene.macroTps));
    h.macroTpsLine = buf;
    std::snprintf(buf, sizeof(buf), "Search TPS: %.0f (%.4f ms/step)",
                  scene.searchTps, sim::tps::msPerStep(scene.searchTps));
    h.searchTpsLine = buf;
    return h;
}

} // namespace fwa::vid
