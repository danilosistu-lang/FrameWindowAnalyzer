#include "sim/nan_precision.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace sim {

// ---------------------------------------------------------------------------
// 12-tier CBF bucket table
//
// Tiers are defined on the CBF window width measured in 240 Hz ticks. The ms
// ranges are the tick bounds scaled by 1000/240 (so a 1.0-tick tier edge is
// exactly 4.1667 ms). Labels follow the in-game legend card wording.
// ---------------------------------------------------------------------------
namespace {

constexpr double kMsPerTick = 1000.0 / 240.0;

constexpr double kT(int n) { return static_cast<double>(n) * kMsPerTick; }

// Tier edges are in 240 Hz ticks; the ms columns are derived from them so the
// two representations can never drift apart. The "8-10 Frames (<24Hz FP)
// (37.5-45.8ms)" row is the spec's own label for the 9-11 tick block.
constexpr NanTier kTiers[kNanTierCount] = {
    // idx sidebar  frameLabel      hzLabel      legendLabel                                     minT  maxT
    { 0, "0-1",   "0-1 Frames",   ">240Hz FP", "0-1 Frames (>240Hz FP) (0.0-4.2ms)",          0.0,  1.0, kT(0),  kT(1)  },
    { 1, "1-2",   "1-2 Frames",   "120-240Hz", "1-2 Frames (120-240Hz FP) (4.2-8.3ms)",       1.0,  2.0, kT(1),  kT(2)  },
    { 2, "2-3",   "2-3 Frames",   "80-120Hz",  "2-3 Frames (80-120Hz FP) (8.3-12.5ms)",       2.0,  3.0, kT(2),  kT(3)  },
    { 3, "3-4",   "3-4 Frames",   "60-80Hz",   "3-4 Frames (60-80Hz FP) (12.5-16.7ms)",       3.0,  4.0, kT(3),  kT(4)  },
    { 4, "4-5",   "4-5 Frames",   "48-60Hz",   "4-5 Frames (48-60Hz FP) (16.7-20.8ms)",       4.0,  5.0, kT(4),  kT(5)  },
    { 5, "5-6",   "5-6 Frames",   "40-48Hz",   "5-6 Frames (40-48Hz FP) (20.8-25.0ms)",       5.0,  6.0, kT(5),  kT(6)  },
    { 6, "6-7",   "6-7 Frames",   "34-40Hz",   "6-7 Frames (34.3-40Hz FP) (25.0-29.2ms)",     6.0,  7.0, kT(6),  kT(7)  },
    { 7, "7-8",   "7-8 Frames",   "30-34Hz",   "7-8 Frames (30-34.3Hz FP) (29.2-33.3ms)",     7.0,  8.0, kT(7),  kT(8)  },
    { 8, "8-9",   "8-9 Frames",   "26-30Hz",   "8-9 Frames (26.7-30Hz FP) (33.3-37.5ms)",     8.0,  9.0, kT(8),  kT(9)  },
    { 9, "9-11",  "8-10 Frames",  "<24Hz FP",  "8-10 Frames (<24Hz FP) (37.5-45.8ms)",        9.0, 11.0, kT(9),  kT(11) },
    {10, "11-13", "11-12 Frames", "<22Hz FP",  "11-12 Frames (<22Hz FP) (45.8-54.2ms)",      11.0, 13.0, kT(11), kT(13) },
    {11, "<=13",  "13+ Frames",   "<=18Hz FP", "13+ Frames (<=18Hz FP) (>54.2ms)",           13.0,  1e9, kT(13), 1e9    },
};

} // namespace

const NanTier& nanTier(uint32_t index) noexcept {
    return kTiers[index < kNanTierCount ? index : kNanTierCount - 1];
}

uint32_t nanTierForWidthTicks(double widthTicks) noexcept {
    // Note the deliberate quirk of the legend grouping: the "<24Hz FP" row is
    // the *wide* 8-10 frame block, so the narrow-end tiers are 0-1 upward.
    if (!(widthTicks >= 0.0)) return 0;
    for (uint32_t i = 0; i < kNanTierCount; ++i) {
        if (widthTicks >= kTiers[i].minTicks && widthTicks < kTiers[i].maxTicks) return i;
    }
    return kNanTierCount - 1;
}

double nanWidthToMs(double widthTicks) noexcept { return widthTicks * kMsPerTick; }
double nanEffectiveHz(double widthTicks) noexcept {
    return widthTicks > 1e-12 ? 240.0 / widthTicks : 0.0;
}

// ---------------------------------------------------------------------------
// Gaussian window probability
// ---------------------------------------------------------------------------
double nanWindowProbability(double widthMs, double sigmaMs) noexcept {
    if (!(sigmaMs > 0.0)) return widthMs > 0.0 ? 1.0 : 0.0;
    if (!(widthMs > 0.0)) return 0.0;
    // Window centred on the optimum: a N(0, sigma) error fits with
    //   P = erf( w / (2 sqrt(2) sigma) )
    const double p = std::erf(widthMs / (2.0 * std::sqrt(2.0) * sigmaMs));
    return std::clamp(p, 0.0, 1.0);
}

// ---------------------------------------------------------------------------
// Nerve inflation profile
// ---------------------------------------------------------------------------
namespace {

double nerveSigma(double sigma0Ms, double kappa, double gamma, double x) noexcept {
    const double xn = std::clamp(x, 0.0, 1.0);
    return sigma0Ms * (1.0 + kappa * std::pow(xn, gamma));
}

// Bivariate standard-normal CDF via Drezner-Wesolowsky style quadrature. Good
// to ~1e-7, plenty for a probability model, and dependency-free.
[[maybe_unused]] double bvnCdf(double h, double k, double rho) {
    if (rho <= -0.9999) return (h + k <= 0.0) ? 0.5 : 0.5 * std::erf(h / std::sqrt(2.0)) +
                                               0.5 * std::erf(k / std::sqrt(2.0));
    if (rho >= 0.9999) {
        // Perfectly correlated: the joint event is the intersection.
        return std::min(0.5 * (1.0 + std::erf(h / std::sqrt(2.0))),
                        0.5 * (1.0 + std::erf(k / std::sqrt(2.0))));
    }
    // Gauss-Legendre 12-point quadrature of the inner integral:
    //   Phi2(h,k) = int_{-inf}^{h} phi(u) Phi((k - rho u)/sqrt(1-rho^2)) du
    static const double n0[] = {
        -0.9815606342467192, -0.9041172563704749, -0.7699026741943047,
        -0.5873179542866175, -0.3678314989981802, -0.1252334085114689,
         0.1252334085114689,  0.3678314989981802,  0.5873179542866175,
         0.7699026741943047,  0.9041172563704749,  0.9815606342467192};
    static const double w0[] = {
        0.0471753363865118, 0.1069393259953184, 0.1600783285433462,
        0.2031674267230659, 0.2334925365383548, 0.2491470458134028,
        0.2491470458134028, 0.2334925365383548, 0.2031674267230659,
        0.1600783285433462, 0.1069393259953184, 0.0471753363865118};

    // Map [-1,1] -> [-6, h]; beyond 6 sigma phi is ~1e-9 and negligible.
    const double lo = -6.0;
    const double hi = std::min(h, 6.0);
    if (hi <= lo) return 0.0;
    const double half = 0.5 * (hi - lo), mid = 0.5 * (hi + lo);
    const double s = std::sqrt(std::max(1e-12, 1.0 - rho * rho));
    constexpr double kInvSqrt2Pi = 0.39894228040143267794;

    double acc = 0.0;
    for (int i = 0; i < 12; ++i) {
        const double u = mid + half * n0[i];
        const double phi = kInvSqrt2Pi * std::exp(-0.5 * u * u);
        const double inner = 0.5 * (1.0 + std::erf(((k - rho * u) / s) / std::sqrt(2.0)));
        acc += w0[i] * phi * inner;
    }
    return std::clamp(acc * half, 0.0, 1.0);
}

// Probability that both inputs of a pair land inside their windows, given the
// 2D validity matrix from the pair search. The matrix is integrated as a
// discretised bivariate normal around the Chebyshev-optimal deltas: cells near
// the optimum get the highest density weight.
double pairJointProbability(const DependentPairInfo& p, double sigmaA_ms, double sigmaB_ms,
                            double corr) {
    const int32_t W = static_cast<int32_t>(p.gridWidth);
    const int32_t H = static_cast<int32_t>(p.gridHeight);
    if (W <= 0 || H <= 0 || p.validityGrid.size() < static_cast<size_t>(W) * static_cast<size_t>(H)) {
        return nanWindowProbability(nanWidthToMs(static_cast<double>(p.gridWidth)),
                                    sigmaA_ms) *
               nanWindowProbability(nanWidthToMs(static_cast<double>(p.gridHeight)),
                                    sigmaB_ms);
    }
    const double kMsPerTick = 1000.0 / 240.0;
    const double sA = std::max(sigmaA_ms, 1e-6);
    const double sB = std::max(sigmaB_ms, 1e-6);
    const double denomA = sA / kMsPerTick;
    const double denomB = sB / kMsPerTick;

    // The exported grid always spans symmetric offsets [-(n/2), +(n/2)], so the
    // cell holding delta 0 is at index n/2. Column i therefore corresponds to
    // deltaA = i - W/2 and row j to deltaB = j - H/2; the Chebyshev optimum is
    // a point inside that coordinate frame. Integrating the bivariate normal
    // density over the frame and summing the mass on valid cells gives the
    // joint success probability, including diagonal coupling.
    const int32_t cA = W / 2;
    const int32_t cB = H / 2;
    const double rho = std::clamp(corr, -0.999, 0.999);
    const double s2 = 1.0 - rho * rho;
    constexpr double kTwoPi = 6.283185307179586;
    const double norm = 1.0 / (kTwoPi * denomA * denomB * std::sqrt(s2));

    double total = 0.0;
    double weightSum = 0.0;
    for (int32_t j = 0; j < H; ++j) {
        for (int32_t i = 0; i < W; ++i) {
            const double da = static_cast<double>(i - cA) / denomA;
            const double db = static_cast<double>(j - cB) / denomB;
            const double q = da * da - 2.0 * rho * da * db + db * db;
            const double wgt = norm * std::exp(-0.5 * q / s2);
            weightSum += wgt;
            if (p.validityGrid[static_cast<size_t>(j) * W + static_cast<size_t>(i)]) {
                total += wgt;
            }
        }
    }
    if (weightSum <= 0.0) return 0.0;
    return std::clamp(total / weightSum, 0.0, 1.0);
}

} // namespace

// ---------------------------------------------------------------------------
// Expected completion time
// ---------------------------------------------------------------------------
double nanExpectedCompletionSec(const std::vector<double>& widthsMs,
                                const NanPrecisionParams& params,
                                double sigma0Ms, bool nerveInflation) {
    const size_t n = widthsMs.size();
    if (n == 0) return params.attemptDurationSec;

    const double attempt = params.attemptDurationSec;
    const double tPerInput = attempt / static_cast<double>(n);
    double survived = 1.0;   // prod_{m<k} p_m
    double acc = 0.0;
    for (size_t k = 0; k < n; ++k) {
        const double x = n > 1 ? static_cast<double>(k) / static_cast<double>(n - 1) : 0.0;
        const double sigma = nerveInflation
                                 ? nerveSigma(sigma0Ms, params.nerveKappa, params.nerveGamma, x)
                                 : sigma0Ms;
        const double p = nanWindowProbability(widthsMs[k], sigma);

        // Time spent reaching input k, then the failure mass at k.
        acc += tPerInput * survived * (1.0 - p);
        survived *= p;
        if (survived <= 0.0) break;
    }
    const double pClear = survived;
    const double expectedAttempt = acc + attempt * pClear;
    if (pClear <= 1e-300) return 1e300;
    return expectedAttempt / pClear;
}

// ---------------------------------------------------------------------------
// Main entry point
// ---------------------------------------------------------------------------
NanPrecisionResult computeNanPrecision(const WindowCountReport& report,
                                       const NanPrecisionParams& params) {
    NanPrecisionResult r;
    r.targetCompletionSec = params.targetCompletionSec;
    r.totalInputs = static_cast<uint32_t>(report.inputs.size());
    r.totalPairs = static_cast<uint32_t>(report.pairs.size());

    // ---- 1. Per-input windows -------------------------------------------
    std::vector<double> widthsMs;
    widthsMs.reserve(report.inputs.size());
    r.inputs.resize(report.inputs.size());

    // Mark paired inputs so single-input p's are not double counted later.
    std::vector<uint8_t> inPair(report.inputs.size(), 0);
    if (params.useDependentPairs) {
        for (const DependentPairInfo& p : report.pairs) {
            if (p.indexA < inPair.size()) inPair[p.indexA] = 1;
            if (p.indexB < inPair.size()) inPair[p.indexB] = 1;
        }
    }

    for (size_t i = 0; i < report.inputs.size(); ++i) {
        const InputWindowResult& w = report.inputs[i];
        NanInputProbability& out = r.inputs[i];
        out.index = i;

        // Physical window: whole surviving ticks plus the CBF overlap of the
        // partial ticks at both ends. For a window of k >= 1 ticks the CBF
        // span already covers [earliest, latest+1); the extra overlap is the
        // fractional width the sub-step scan found outside that span. A
        // CBF-only window (k == 0) is just the sub-step width.
        double widthTicks = w.cbfWidthTicks;
        if (w.frameWindowWidth >= 1) {
            const double tickSpan = static_cast<double>(w.frameWindowWidth);
            widthTicks = std::max(tickSpan, w.cbfWidthTicks);
        }

        out.widthTicks = widthTicks;
        // Convert with the rate the count actually ran at. A macro counted at
        // 6000 TPS has 25x more steps per second, so a fixed 240 Hz constant
        // would overstate every window by 25x.
        const double rateTps = w.macroTps > 0.0 ? w.macroTps : sim::tps::kNativeTps;
        out.macroTps = rateTps;
        out.widthMs = sim::tps::ticksToMs(widthTicks, rateTps);
        out.effectiveHz = widthTicks > 1e-12 ? rateTps / widthTicks : 0.0;
        out.tier = nanTierForWidthTicks(sim::tps::to240Frames(widthTicks, rateTps));
        out.inPair = inPair[i] != 0;
        widthsMs.push_back(out.widthMs);
    }

    // ---- 2. Sigma solve (Brent-style bracket + bisection) ---------------
    auto fillProbabilities = [&](double sigma0Ms, bool nerve) {
        const size_t n = r.inputs.size();
        for (size_t k = 0; k < n; ++k) {
            const double x = n > 1 ? static_cast<double>(k) / static_cast<double>(n - 1) : 0.0;
            const double sigma = nerve
                                     ? nerveSigma(sigma0Ms, params.nerveKappa, params.nerveGamma, x)
                                     : sigma0Ms;
            r.inputs[k].sigmaMs = sigma;
            r.inputs[k].p = nanWindowProbability(r.inputs[k].widthMs, sigma);
        }
    };

    if (params.solveRequiredSigma && !widthsMs.empty()) {
        // E[T] increases with sigma (a sloppier player clears less often), so
        // the allowed precision is the LARGEST sigma with E[T] <= target: the
        // root of E[T](sigma) - target on [0.001, 200] ms.
        // Spec bracket is fixed at [0.001, 200] ms; if the target is met even
        // at the upper bound the solve clamps there and flags itself.
        const double lo = params.sigmaSearchLoMs;
        const double hi = params.sigmaSearchHiMs;
        const double flo = nanExpectedCompletionSec(widthsMs, params, lo, true);
        const double fhi = nanExpectedCompletionSec(widthsMs, params, hi, true);

        if (flo >= params.targetCompletionSec) {
            // Even machine-perfect timing cannot finish inside the target.
            r.nerveSigma0Ms = lo;
            r.solved = true;
        } else if (fhi <= params.targetCompletionSec) {
            // Even 200 ms of jitter finishes inside the target: clamp.
            r.nerveSigma0Ms = hi;
            r.solved = true;
            r.clampedAtUpperBound = true;
        } else {
            double a = lo, b = hi;
            for (uint32_t it = 0; it < params.bisectionIters; ++it) {
                const double mid = 0.5 * (a + b);
                const double f = nanExpectedCompletionSec(widthsMs, params, mid, true);
                // f > target: this sigma is too sloppy, shrink the upper bound.
                if (f > params.targetCompletionSec) b = mid; else a = mid;
                r.bisectionIterations = it + 1;
                if ((b - a) <= 1e-6 * std::max(1.0, mid)) break;
            }
            r.nerveSigma0Ms = 0.5 * (a + b);
            r.solved = true;
        }
    } else {
        r.nerveSigma0Ms = params.sigma0Ms;
    }

    // Raw variant (no nerve inflation) at the same target.
    {
        const double lo = params.sigmaSearchLoMs;
        const double hi = params.sigmaSearchHiMs;
        const double flo = nanExpectedCompletionSec(widthsMs, params, lo, false);
        const double fhi = nanExpectedCompletionSec(widthsMs, params, hi, false);
        if (flo >= params.targetCompletionSec) {
            r.rawSigma0Ms = lo;
        } else if (fhi <= params.targetCompletionSec) {
            r.rawSigma0Ms = hi;
            r.clampedAtUpperBound = true;
        } else {
            double a = lo, b = hi;
            for (uint32_t it = 0; it < params.bisectionIters; ++it) {
                const double mid = 0.5 * (a + b);
                const double f = nanExpectedCompletionSec(widthsMs, params, mid, false);
                if (f > params.targetCompletionSec) b = mid; else a = mid;
                if ((b - a) <= 1e-6 * std::max(1.0, mid)) break;
            }
            r.rawSigma0Ms = 0.5 * (a + b);
        }
    }
    if (!r.solved) r.rawSigma0Ms = params.sigma0Ms;

    r.rawPrecisionSigmaPerSec = r.rawSigma0Ms > 1e-12 ? 1000.0 / r.rawSigma0Ms : 0.0;
    r.nerveInflatedSigmaPerSec =
        r.nerveSigma0Ms > 1e-12 ? 1000.0 / r.nerveSigma0Ms : 0.0;

    // ---- 3. Statistics at the requested sigma ---------------------------
    fillProbabilities(params.sigma0Ms, true);
    {
        double survived = 1.0;
        for (const NanInputProbability& ip : r.inputs) survived *= ip.p;
        r.pClear = survived;
        r.expectedAttemptSec = params.attemptDurationSec;
        // E[T] = E[T_attempt] / P_clear with the attempt term accounting for
        // the time spent until each failure, as in the spec formula.
        r.expectedCompletionSec =
            nanExpectedCompletionSec(widthsMs, params, params.sigma0Ms, true);
    }

    // ---- 4. Statistics at the solved sigma ------------------------------
    fillProbabilities(r.nerveSigma0Ms, true);
    {
        double survived = 1.0;
        for (const NanInputProbability& ip : r.inputs) survived *= ip.p;
        r.solvedPClear = survived;
        r.solvedExpectedCompletionSec =
            nanExpectedCompletionSec(widthsMs, params, r.nerveSigma0Ms, true);
    }

    // Restore the requested-sigma probabilities for the per-input table (the UI
    // shows the headline at sigma0, with solved values in the summary line).
    fillProbabilities(params.sigma0Ms, true);

    // ---- 5. Dependent pair bivariate integration ------------------------
    double gainSum = 0.0;
    if (params.useDependentPairs) {
        for (const DependentPairInfo& p : report.pairs) {
            if (p.indexA >= r.inputs.size() || p.indexB >= r.inputs.size()) continue;
            const NanInputProbability& a = r.inputs[p.indexA];
            const NanInputProbability& b = r.inputs[p.indexB];
            NanPairContribution c;
            c.indexA = p.indexA;
            c.indexB = p.indexB;
            c.pIndependent = a.p * b.p;
            // Widths in ticks -> ms for the joint integral.
            c.pJoint = pairJointProbability(
                p, std::max(a.sigmaMs, 1e-3), std::max(b.sigmaMs, 1e-3), params.pairCorrelation);
            c.gain = c.pIndependent > 1e-300 ? c.pJoint / c.pIndependent : 1.0;
            gainSum += c.gain;
            r.pairs.push_back(c);
        }
        if (!r.pairs.empty()) r.pairJointGain = gainSum / static_cast<double>(r.pairs.size());
    }

    // ---- 6. 12-tier tally -----------------------------------------------
    uint32_t counted = 0;
    for (const NanInputProbability& ip : r.inputs) {
        NanTierSummary& t = r.tiers[std::min<uint32_t>(ip.tier, kNanTierCount - 1)];
        t.tierIndex = std::min<uint32_t>(ip.tier, kNanTierCount - 1);
        ++t.inputs;
        t.expectedClicksExact += ip.p;
        ++counted;
    }
    for (uint32_t i = 0; i < kNanTierCount; ++i) {
        NanTierSummary& t = r.tiers[i];
        t.tierIndex = i;
        t.expectedClicks = static_cast<uint32_t>(std::lround(t.expectedClicksExact));
        t.fraction = counted > 0 ? static_cast<double>(t.inputs) / static_cast<double>(counted) : 0.0;
    }
    double cum = 0.0;
    for (uint32_t i = 0; i < kNanTierCount; ++i) {
        cum += r.tiers[i].fraction;
        r.tiers[i].cumulativeFraction = cum;
    }

    return r;
}

// ---------------------------------------------------------------------------
// Serialization
// ---------------------------------------------------------------------------
std::vector<std::string> NanPrecisionResult::legendRows() const {
    std::vector<std::string> rows;
    rows.reserve(kNanTierCount);
    for (uint32_t i = 0; i < kNanTierCount; ++i) rows.emplace_back(nanTier(i).legendLabel);
    return rows;
}

std::string nanPrecisionToJson(const NanPrecisionResult& r) {
    std::ostringstream o;
    char buf[512];

    o << "  \"nanPrecision\": {\n";
    std::snprintf(buf, sizeof(buf),
                  "    \"rawSigma0Ms\": %.6f,\n"
                  "    \"nerveSigma0Ms\": %.6f,\n"
                  "    \"rawPrecisionSigmaPerSec\": %.2f,\n"
                  "    \"nerveInflatedSigmaPerSec\": %.2f,\n"
                  "    \"targetCompletionSec\": %.1f,\n"
                  "    \"pClear\": %.9g,\n"
                  "    \"expectedCompletionSec\": %.6g,\n"
                  "    \"solvedPClear\": %.9g,\n"
                  "    \"solvedExpectedCompletionSec\": %.6g,\n"
                  "    \"totalInputs\": %u,\n"
                  "    \"totalPairs\": %u,\n"
                  "    \"pairJointGain\": %.6f,\n"
                  "    \"solved\": %s,\n"
                  "    \"bisectionIterations\": %u,\n",
                  r.rawSigma0Ms, r.nerveSigma0Ms,
                  r.rawPrecisionSigmaPerSec, r.nerveInflatedSigmaPerSec,
                  r.targetCompletionSec, r.pClear, r.expectedCompletionSec,
                  r.solvedPClear, r.solvedExpectedCompletionSec,
                  r.totalInputs, r.totalPairs, r.pairJointGain,
                  r.solved ? "true" : "false", r.bisectionIterations);
    o << buf;

    o << "    \"tiers\": [\n";
    for (uint32_t i = 0; i < kNanTierCount; ++i) {
        const NanTier& t = nanTier(i);
        const NanTierSummary& s = r.tiers[i];
        std::snprintf(buf, sizeof(buf),
                      "      {\"tier\": %u, \"label\": \"%s\", \"minMs\": %.4f, \"maxMs\": %.4f, "
                      "\"inputs\": %u, \"expectedClicks\": %u, \"fraction\": %.6f}%s\n",
                      i, t.legendLabel, t.minMs, t.maxMs, s.inputs, s.expectedClicks,
                      s.fraction, i + 1 < kNanTierCount ? "," : "");
        o << buf;
    }
    o << "    ],\n";

    o << "    \"inputs\": [\n";
    for (size_t i = 0; i < r.inputs.size(); ++i) {
        const NanInputProbability& ip = r.inputs[i];
        std::snprintf(buf, sizeof(buf),
                      "      {\"index\": %zu, \"widthTicks\": %.6f, \"widthMs\": %.6f, "
                      "\"effectiveHz\": %.3f, \"sigmaMs\": %.6f, \"p\": %.9g, "
                      "\"tier\": %u, \"inPair\": %s}%s\n",
                      ip.index, ip.widthTicks, ip.widthMs, ip.effectiveHz, ip.sigmaMs, ip.p,
                      ip.tier, ip.inPair ? "true" : "false",
                      i + 1 < r.inputs.size() ? "," : "");
        o << buf;
    }
    o << "    ],\n";

    o << "    \"pairs\": [\n";
    for (size_t i = 0; i < r.pairs.size(); ++i) {
        const NanPairContribution& c = r.pairs[i];
        std::snprintf(buf, sizeof(buf),
                      "      {\"a\": %zu, \"b\": %zu, \"pIndependent\": %.9g, "
                      "\"pJoint\": %.9g, \"gain\": %.6f}%s\n",
                      c.indexA, c.indexB, c.pIndependent, c.pJoint, c.gain,
                      i + 1 < r.pairs.size() ? "," : "");
        o << buf;
    }
    o << "    ]\n";
    o << "  }";
    return o.str();
}

} // namespace sim
