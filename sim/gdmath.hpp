#pragma once

// Strict floating-point helpers matching Geometry Dash 2.2081 (Windows x64):
// IEEE-754 float/double, no FMA contraction, no fast-math, no reassociation.

#include <cmath>
#include <cstdint>
#include <algorithm>

#if defined(_MSC_VER)
#  pragma fp_contract(off)
#elif defined(__clang__)
#  pragma STDC FP_CONTRACT OFF
#endif

namespace sim {

// ---------------------------------------------------------------------------
// Physical constants (bit-exact doubles used by GD 2.2081)
// ---------------------------------------------------------------------------
inline constexpr double kGravity          = 0.9581990242004395;
inline constexpr double kJumpImpulseCube  = 11.180031776428223;
inline constexpr double kJumpImpulseRobot = 11.180031776428223;
inline constexpr double kJumpImpulseUfo   = 8.40000057220459;
inline constexpr double kJumpImpulseBall  = 0.0; // ball uses a gravity flip
inline constexpr double kShipThrust       = 0.800000011920929;
inline constexpr double kWaveSlopeNormal  = 1.0;
inline constexpr double kWaveSlopeMini    = 2.0;

inline constexpr double kSpeedSlow    = 0.7850000262260437; // 0.7x
inline constexpr double kSpeedNormal  = 0.9000000357627869; // 1.0x
inline constexpr double kSpeedFast    = 1.1100000143051147; // 2.0x
inline constexpr double kSpeedFaster  = 1.3350000381469727; // 3.0x
inline constexpr double kSpeedFastest = 1.6649999618530273; // 4.0x

inline constexpr double kBaseSpeedMult   = 5.7700018882751465;
inline constexpr double kPhysicsStepDt   = 0.25;  // 240 steps / second
inline constexpr double kTimeWarpDefault = 1.0;
inline constexpr double kMinTimeWarp     = 0.02;
inline constexpr double kMaxTimeWarp     = 4.0;

// Hitboxes
inline constexpr double kPlayerSize      = 30.0;
inline constexpr double kMiniScale       = 0.6;
inline constexpr double kHitboxInner     = 0.9;   // inner solid hitbox factor
inline constexpr double kHazardHitbox    = 0.3;   // "danger zone" of a spike

// ---------------------------------------------------------------------------
// Rounding exactly like PlayerObject::setYVelocity
// ---------------------------------------------------------------------------
[[nodiscard]] inline double gdRound3(double v) noexcept {
    return std::round(v * 1000.0) / 1000.0;
}

[[nodiscard]] inline float gdRound3f(float v) noexcept {
    return std::round(v * 1000.0f) / 1000.0f;
}

[[nodiscard]] inline double gdClamp(double v, double lo, double hi) noexcept {
    return v < lo ? lo : (v > hi ? hi : v);
}

[[nodiscard]] inline double gdLerp(double a, double b, double t) noexcept {
    return a + (b - a) * t;
}

inline constexpr double kPi = 3.14159265358979323846;

[[nodiscard]] inline double degToRad(double deg) noexcept {
    return deg * (kPi / 180.0);
}

[[nodiscard]] inline double radToDeg(double rad) noexcept {
    return rad * (180.0 / kPi);
}

// ---------------------------------------------------------------------------
// Deterministic MSVC LCG RNG (the one GD uses via rand())
// ---------------------------------------------------------------------------
struct Lcg {
    uint32_t state = 1u;

    void seed(uint32_t s) noexcept { state = s ? s : 1u; }

    // state = state * 214013 + 2531011; result = (state >> 16) & 0x7FFF
    [[nodiscard]] int32_t next15() noexcept {
        state = state * 214013u + 2531011u;
        return static_cast<int32_t>((state >> 16) & 0x7FFFu);
    }

    [[nodiscard]] double next01() noexcept {
        return static_cast<double>(next15()) / 32767.0;
    }

    // Reverse the LCG one step (used to recover the pre-state of a seed).
    [[nodiscard]] static uint32_t prev(uint32_t s) noexcept {
        // Modular inverse of 214013 modulo 2^32.
        constexpr uint64_t inv = 3115528533ull;
        return static_cast<uint32_t>((static_cast<uint64_t>(s) - 2531011ull) * inv);
    }
};

// FNV-1a 64 for trigger-state memoization.
inline constexpr uint64_t kFnvOffset = 1469598103934665603ull;
inline constexpr uint64_t kFnvPrime  = 1099511628211ull;

[[nodiscard]] inline uint64_t fnv1a(uint64_t h, const void* data, size_t n) noexcept {
    const auto* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= kFnvPrime;
    }
    return h;
}

[[nodiscard]] inline uint64_t fnv1a(uint64_t h, uint64_t v) noexcept {
    return fnv1a(h, &v, sizeof(v));
}

// ---------------------------------------------------------------------------
// Vectors and intersection predicates
// ---------------------------------------------------------------------------
struct Vec2 {
    double x = 0.0, y = 0.0;

    constexpr Vec2 operator+(Vec2 o) const noexcept { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(Vec2 o) const noexcept { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(double s) const noexcept { return {x * s, y * s}; }
    constexpr bool operator==(const Vec2&) const noexcept = default;

    [[nodiscard]] constexpr double lengthSq() const noexcept { return x * x + y * y; }
};

struct Aabb {
    Vec2 min{}, max{};

    [[nodiscard]] constexpr bool overlaps(const Aabb& o) const noexcept {
        return min.x <= o.max.x && o.min.x <= max.x &&
               min.y <= o.max.y && o.min.y <= max.y;
    }
    [[nodiscard]] constexpr bool contains(Vec2 p) const noexcept {
        return p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y;
    }
    [[nodiscard]] constexpr Vec2 center() const noexcept {
        return {(min.x + max.x) * 0.5, (min.y + max.y) * 0.5};
    }
};

// Separating-axis test for two 2D OBBs.
[[nodiscard]] inline bool obbIntersect(
    Vec2 ca, Vec2 halfA, double angleA,
    Vec2 cb, Vec2 halfB, double angleB) noexcept
{
    const double ca_ = std::cos(angleA), sa_ = std::sin(angleA);
    const double cb_ = std::cos(angleB), sb_ = std::sin(angleB);

    const Vec2 axes[4] = {
        {ca_, sa_}, {-sa_, ca_}, {cb_, sb_}, {-sb_, cb_}
    };
    const Vec2 d = cb - ca;

    for (const Vec2& ax : axes) {
        // Projection radii
        const double ra = halfA.x * std::fabs(ca_ * ax.x + sa_ * ax.y) +
                          halfA.y * std::fabs(-sa_ * ax.x + ca_ * ax.y);
        const double rb = halfB.x * std::fabs(cb_ * ax.x + sb_ * ax.y) +
                          halfB.y * std::fabs(-sb_ * ax.x + cb_ * ax.y);
        const double dist = std::fabs(d.x * ax.x + d.y * ax.y);
        if (dist > ra + rb) return false;
    }
    return true;
}

// Point vs. rotated rectangle.
[[nodiscard]] inline bool pointInObb(Vec2 p, Vec2 c, Vec2 half, double angle) noexcept {
    const double cs = std::cos(-angle), sn = std::sin(-angle);
    const Vec2 d = p - c;
    const double lx = d.x * cs - d.y * sn;
    const double ly = d.x * sn + d.y * cs;
    return std::fabs(lx) <= half.x && std::fabs(ly) <= half.y;
}

} // namespace sim
