#pragma once

// Mirror of the live PlayerObject state used for the deterministic sim and
// for resync verification during macro playback.

#include <Geode/Geode.hpp>

#include "sim/gd.hpp"

namespace fwa {

// Snapshot the real player into a sim::PlayerState.
sim::PlayerState capturePlayerState(PlayerObject* player);

// Compare a simulated state against the live one (for desync detection).
struct DesyncReport {
    bool desynced = false;
    double dx = 0.0, dy = 0.0, dvy = 0.0;
    int modeMismatch = 0;
    int groundMismatch = 0;
};

DesyncReport compareStates(const sim::PlayerState& sim, const sim::PlayerState& live,
                           double posTolerance = 0.5, double vyTolerance = 0.05);

} // namespace fwa
