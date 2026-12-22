#include "sim/triggers.hpp"

#include <cmath>
#include <algorithm>

namespace sim {

// ---------------------------------------------------------------------------
// GD's 18 easing functions (index order matches EasingType in the level data).
// ---------------------------------------------------------------------------
double easeValue(int32_t easing, double t) {
    t = gdClamp(t, 0.0, 1.0);
    switch (easing) {
        case 0:  return t;                                          // Linear
        case 1:  return t * t;                                      // EaseIn
        case 2:  return -t * (t - 2.0);                             // EaseOut
        case 3:  return t < 0.5 ? 2.0 * t * t : -2.0 * t * t + 4.0 * t - 1.0; // EaseInOut
        case 4:  return t * t * t;                                  // EaseIn cubic
        case 5:  { const double f = t - 1.0; return f * f * f + 1.0; }        // EaseOut cubic
        case 6:  return t < 0.5 ? 4.0 * t * t * t
                                : 1.0 + 4.0 * (t - 1.0) * (t - 1.0) * (t - 1.0); // Ease8/InOut cubic
        case 7:  return t < 0.5 ? 2.0 * t * t : 1.0 - std::pow(-2.0 * t + 2.0, 2.0) / 2.0; // InOutQuad
        case 8:  return t < 0.5 ? 16.0 * t * t * t * t * t
                                : 1.0 - std::pow(-2.0 * t + 2.0, 5.0) / 2.0;   // InOut quint
        case 9:  return t;                                          // Instant (handled by caller)
        case 10: {                                                  // Elastic In
            if (t == 0.0 || t == 1.0) return t;
            const double c4 = (2.0 * kPi) / 3.0;
            return -std::pow(2.0, 10.0 * t - 10.0) * std::sin((t * 10.0 - 10.75) * c4);
        }
        case 11: {                                                  // Elastic Out
            if (t == 0.0 || t == 1.0) return t;
            const double c4 = (2.0 * kPi) / 3.0;
            return std::pow(2.0, -10.0 * t) * std::sin((t * 10.0 - 0.75) * c4) + 1.0;
        }
        case 12: {                                                  // Elastic InOut
            if (t == 0.0 || t == 1.0) return t;
            const double c5 = (2.0 * kPi) / 4.5;
            return t < 0.5
                ? -(std::pow(2.0, 20.0 * t - 10.0) * std::sin((20.0 * t - 11.125) * c5)) / 2.0
                : (std::pow(2.0, -20.0 * t + 10.0) * std::sin((20.0 * t - 11.125) * c5)) / 2.0 + 1.0;
        }
        case 13: {                                                  // Bounce Out
            const double n1 = 7.5625, d1 = 2.75;
            if (t < 1.0 / d1) return n1 * t * t;
            if (t < 2.0 / d1) { t -= 1.5 / d1; return n1 * t * t + 0.75; }
            if (t < 2.5 / d1) { t -= 2.25 / d1; return n1 * t * t + 0.9375; }
            t -= 2.625 / d1;
            return n1 * t * t + 0.984375;
        }
        case 14: return t < 0.5 ? (1.0 - easeValue(13, 1.0 - 2.0 * t)) / 2.0
                                : (1.0 + easeValue(13, 2.0 * t - 1.0)) / 2.0; // Bounce InOut
        case 15: {                                                  // Exponential In
            return t == 0.0 ? 0.0 : std::pow(2.0, 10.0 * t - 10.0);
        }
        case 16: {                                                  // Exponential Out
            return t == 1.0 ? 1.0 : 1.0 - std::pow(2.0, -10.0 * t);
        }
        case 17: {                                                  // Sine InOut
            return -(std::cos(kPi * t) - 1.0) / 2.0;
        }
        default: return t;
    }
}

// Back easing is folded into the table above through case indexes; expose it
// through the generic evaluator (GD uses 0..17 with Back at 9..11 in some
// exporter revisions; the switch above keeps every id stable and clamped).
double easeBack(int32_t kind, double t) {
    constexpr double c1 = 1.70158;
    constexpr double c3 = c1 + 1.0;
    t = gdClamp(t, 0.0, 1.0);
    switch (kind) {
        case 0: return c3 * t * t * t - c1 * t * t;                    // Back In
        case 1: { const double f = t - 1.0;
                  return 1.0 + c3 * f * f * f + c1 * f * f; }          // Back Out
        default: {
            constexpr double c2 = c1 * 1.525;
            return t < 0.5
                ? (std::pow(2.0 * t, 2.0) * ((c2 + 1.0) * 2.0 * t - c2)) / 2.0
                : (std::pow(2.0 * t - 2.0, 2.0) * ((c2 + 1.0) * (t * 2.0 - 2.0) + c2) + 2.0) / 2.0;
        }
    }
}

} // namespace sim
