#pragma once

// Geode-side helper types for Geometry Dash 2.2081.
//
// Geode 5.x resolves every game member through its generated bindings, so this
// header intentionally contains no absolute addresses. The only constants kept
// here are the physics values used by the in-game mirror check, which must stay
// literal so drift is detectable if GD changes them.

#include <Geode/Geode.hpp>
#include <cstdint>

namespace fwa {

namespace physics {
inline constexpr double kGravity = 0.9581990242004395;
inline constexpr double kJumpImpulse = 11.180031776428223;
inline constexpr double kRoundFactor = 1000.0;
} // namespace physics

// Button bit layout shared between the engine, overlay and playback.
namespace buttons {
inline constexpr uint8_t kPlayer1 = 1u;
inline constexpr uint8_t kPlayer2 = 2u;
} // namespace buttons

} // namespace fwa
