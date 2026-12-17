#pragma once

// TPS & search-rate core.
//
// Everything in the simulator is measured in *physics steps*. Stock GD runs
// 240 steps per second; this module lets a macro, a search, a replay or a video
// render run at an arbitrary rate (240 / 360 / 480 / 1000 / 2400 / 6000 / ...)
// while keeping every real-time quantity (seconds, milliseconds, "240 Hz
// equivalent frames") exact.
//
// The key primitive is `Game::stepScale`: a factor on the physics delta of
// every step. A game with stepScale = 240/tps advances exactly 1/tps seconds
// per step, so a 6000 TPS replay advances 0.1666.. ms per step instead of
// 4.1666.. ms. Because `Player::stepPhysics` normalises by kPhysicsStepDt,
// scaling the delta scales the integrated motion linearly and no constant has
// to be duplicated.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace sim::tps {

// Bounds accepted everywhere a rate can be entered (UI, CLI, IR).
inline constexpr double kMinTps = 60.0;
inline constexpr double kMaxTps = 24000.0;
inline constexpr double kNativeTps = 240.0;

// The quick-pick rates offered by the TPS page and the CLI.
inline constexpr double kPresetRates[] = {240.0, 360.0, 480.0, 1000.0, 2400.0, 6000.0};
inline constexpr uint32_t kPresetCount = 6;

[[nodiscard]] inline bool isValidTps(double tps) noexcept {
    return std::isfinite(tps) && tps >= kMinTps && tps <= kMaxTps;
}

[[nodiscard]] inline double clampTps(double tps) noexcept {
    if (!std::isfinite(tps) || tps <= 0.0) return kNativeTps;
    return std::clamp(tps, kMinTps, kMaxTps);
}

// 1 / tps seconds per step.
[[nodiscard]] inline double stepSeconds(double tps) noexcept {
    return 1.0 / clampTps(tps);
}

// Physics-delta multiplier to store in Game::stepScale.
[[nodiscard]] inline double stepScaleFor(double tps) noexcept {
    return kNativeTps / clampTps(tps);
}

// Convert a step count at `fromTps` into the equivalent step count at `toTps`.
[[nodiscard]] inline double convertSteps(double steps, double fromTps, double toTps) noexcept {
    return steps * (clampTps(toTps) / clampTps(fromTps));
}

// Convert a duration measured in `tps` ticks into milliseconds.
[[nodiscard]] inline double ticksToMs(double ticks, double tps) noexcept {
    return ticks * 1000.0 / clampTps(tps);
}

// Convert milliseconds into ticks at `tps`.
[[nodiscard]] inline double msToTicks(double ms, double tps) noexcept {
    return ms * clampTps(tps) / 1000.0;
}

// Width in `tps` ticks expressed in stock 240 Hz frames.
[[nodiscard]] inline double to240Frames(double ticks, double tps) noexcept {
    return ticks * (kNativeTps / clampTps(tps));
}

// Width in stock 240 Hz frames expressed in `tps` ticks.
[[nodiscard]] inline double from240Frames(double frames, double tps) noexcept {
    return frames * (clampTps(tps) / kNativeTps);
}

// Human-readable "6000 TPS (0.1667 ms/step)" style label.
// ---------------------------------------------------------------------------
// Step accumulator
// ---------------------------------------------------------------------------
// Rates that are not a multiple of 240 need a fractional number of physics steps
// per native frame (1000 TPS = 4.1667). This accumulator keeps the remainder so
// the long-run average is exact: `advance()` returns the whole steps owed for
// one frame and carries the fraction into the next frame.
class StepAccumulator {
public:
    void reset() noexcept { acc_ = 0.0; }

    // Whole steps owed for one native 240 Hz frame at `tps`. `maxSteps` clamps
    // the result so a pathological rate can never stall the render thread.
    [[nodiscard]] uint32_t advance(double tps, uint32_t maxSteps = 1024) noexcept {
        const double scaled = clampTps(tps) / kNativeTps;
        acc_ += scaled;
        const double whole = std::floor(acc_);
        acc_ -= whole;
        const uint32_t steps = static_cast<uint32_t>(whole);
        return steps < 1 ? 1 : (steps > maxSteps ? maxSteps : steps);
    }

    // Steps owed for an explicit frame duration (used by the clip exporter).
    [[nodiscard]] uint32_t advanceFor(double frameSeconds, double tps,
                                      uint32_t maxSteps = 1024) noexcept {
        const double scaled = clampTps(tps) * frameSeconds;
        acc_ += scaled;
        const double whole = std::floor(acc_);
        acc_ -= whole;
        const uint32_t steps = static_cast<uint32_t>(whole);
        return steps < 1 ? 1 : (steps > maxSteps ? maxSteps : steps);
    }

    [[nodiscard]] double remainder() const noexcept { return acc_; }

private:
    double acc_ = 0.0;
};

[[nodiscard]] inline double msPerStep(double tps) noexcept {
    return 1000.0 / clampTps(tps);
}

} // namespace sim::tps
