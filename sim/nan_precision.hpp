#pragma once

// NaN Precision — probabilistic completion model on top of the frame-window
// counter.
//
// The frame-window counter answers "how wide is the window?" in a purely
// geometric way (ticks / sub-ticks). NaN Precision answers the *statistical*
// question: given a human execution jitter of sigma milliseconds, how often do
// you clear the level, and what sigma do you need to hit a target completion
// time (default: one day)?
//
// Model
// -----
//   * Every input window of width w (ms) succeeds with
//         p_i(sigma) = erf( w_i / (2 * sqrt(2) * sigma) )
//     i.e. the probability that a N(0, sigma) timing error lands inside a
//     window centred on the optimum.
//   * Dependent click pairs are integrated as a *bivariate* Gaussian over the
//     2D validity matrix produced by the pair search, so coupled clicks are not
//     double-counted as independent.
//   * "Nerve Inflation" models the fact that a human gets sloppier deep into a
//     run:  sigma_k = sigma0 * (1 + kappa * x_k^gamma), x_k = k / (N-1).
//   * Expected completion time
//         P_clear      = prod p_k
//         E[T_attempt] = sum_k t_k (prod_{m<k} p_m)(1 - p_k) + L * P_clear
//         E[T]         = E[T_attempt] / P_clear
//     and the required sigma0 is solved by Brent/bisection on
//     sigma0 in [0.001, 200] ms so that E[T] == targetCompletionSec.
//   * Certified precision is reported in sigma/s (= 1000 / sigma_ms), matching
//     the in-game readout, e.g. "383.23 sigma/s" raw and "431.12 sigma/s"
//     once nerve inflation is accounted for.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "sim/window_counter.hpp"

namespace sim {

// ---------------------------------------------------------------------------
// 12-tier CBF bucket table
// ---------------------------------------------------------------------------
inline constexpr uint32_t kNanTierCount = 12;

struct NanTier {
    uint8_t     index = 0;
    const char* sidebarLabel = "0-1";     // left-hand tally stack ("<=13" is last)
    const char* frameLabel = "0-1 Frames";
    const char* hzLabel = ">240Hz FP";
    const char* legendLabel = "0-1 Frames (>240Hz FP) (0.0-4.2ms)";
    double      minTicks = 0.0;           // inclusive
    double      maxTicks = 1.0;           // exclusive (last tier: +inf)
    double      minMs = 0.0;
    double      maxMs = 4.166666666666667;
};

[[nodiscard]] const NanTier& nanTier(uint32_t index) noexcept;
// Bucket a CBF width (in 240 Hz ticks) into one of the 12 tiers.
[[nodiscard]] uint32_t nanTierForWidthTicks(double widthTicks) noexcept;
// Width (ticks) -> milliseconds at the fixed 240 Hz physics rate.
[[nodiscard]] double nanWidthToMs(double widthTicks) noexcept;
// Width (ticks) -> effective "frame-perfect Hz" (240 / width).
[[nodiscard]] double nanEffectiveHz(double widthTicks) noexcept;

// ---------------------------------------------------------------------------
// Parameters
// ---------------------------------------------------------------------------
struct NanPrecisionParams {
    double sigma0Ms = 6.5;            // human jitter at the start of a run
    double nerveKappa = 0.35;         // nerve inflation slope
    double nerveGamma = 1.5;          // nerve inflation exponent
    double targetCompletionSec = 86400.0;  // 24 hours
    double attemptDurationSec = 60.0; // wall-clock length of one attempt
    double sigmaSearchLoMs = 0.001;   // bisection bracket
    double sigmaSearchHiMs = 200.0;
    uint32_t bisectionIters = 96;
    bool  solveRequiredSigma = true;  // solve sigma0 for the target time
    bool  useDependentPairs = true;   // bivariate pair integration
    double pairCorrelation = 0.0;     // rho used for the bivariate normal
    std::string label;                // optional ("NaN Precision", ...)
};

// ---------------------------------------------------------------------------
// Results
// ---------------------------------------------------------------------------
struct NanInputProbability {
    size_t   index = 0;
    double   widthTicks = 0.0;
    double   macroTps = 240.0;    // rate the count ran at (ticks are 1/tps s)
    double   widthMs = 0.0;
    double   effectiveHz = 0.0;
    double   sigmaMs = 0.0;       // sigma applied to this input
    double   p = 0.0;             // success probability under sigmaMs
    uint32_t tier = 0;
    bool     inPair = false;      // joint-integrated with a partner
};

struct NanTierSummary {
    uint32_t tierIndex = 0;
    uint32_t inputs = 0;              // how many inputs land in this tier
    uint32_t expectedClicks = 0;      // rounded expected clicks (UI tally)
    double   expectedClicksExact = 0.0;
    double   fraction = 0.0;          // share of all inputs
    double   cumulativeFraction = 0.0;// stacked sidebar cumulative
};

struct NanPairContribution {
    size_t indexA = 0, indexB = 0;
    double pIndependent = 0.0;   // p_a * p_b
    double pJoint = 0.0;         // bivariate integral over the validity grid
    double gain = 0.0;           // pJoint / pIndependent
};

struct NanPrecisionResult {
    // Solved sigmas and the headline sigma/s readouts.
    double rawSigma0Ms = 0.0;
    double nerveSigma0Ms = 0.0;
    double rawPrecisionSigmaPerSec = 0.0;         // 1000 / rawSigma0Ms
    double nerveInflatedSigmaPerSec = 0.0;        // 1000 / nerveSigma0Ms

    // Completion statistics at the requested sigma (params.sigma0Ms) ...
    double pClear = 0.0;
    double expectedAttemptSec = 0.0;
    double expectedCompletionSec = 0.0;
    // ... and at the solved sigma.
    double solvedPClear = 0.0;
    double solvedExpectedCompletionSec = 0.0;
    double targetCompletionSec = 86400.0;

    uint32_t totalInputs = 0;
    uint32_t totalPairs = 0;
    double   pairJointGain = 0.0;      // mean joint / independent ratio
    bool     solved = false;           // bisection converged inside the bracket
    bool     clampedAtUpperBound = false;  // target met at sigma = 200 ms
    uint32_t bisectionIterations = 0;

    std::vector<NanInputProbability> inputs;
    std::array<NanTierSummary, kNanTierCount> tiers{};
    std::vector<NanPairContribution> pairs;

    // Convenience: the legend card rows ("8-10 Frames (<24Hz FP) (37.5-45.8ms)").
    std::vector<std::string> legendRows() const;
};

// ---------------------------------------------------------------------------
// Core entry point
// ---------------------------------------------------------------------------
NanPrecisionResult computeNanPrecision(const WindowCountReport& report,
                                       const NanPrecisionParams& params = {});

// Probability that a N(0, sigma) error fits inside a window of width `widthMs`.
[[nodiscard]] double nanWindowProbability(double widthMs, double sigmaMs) noexcept;

// Expected completion time for a given sigma0 (exposed for self-tests).
[[nodiscard]] double nanExpectedCompletionSec(
    const std::vector<double>& widthsMs, const NanPrecisionParams& params,
    double sigma0Ms, bool nerveInflation);

// JSON block for report exports (no trailing comma; caller embeds it).
std::string nanPrecisionToJson(const NanPrecisionResult& r);

} // namespace sim
