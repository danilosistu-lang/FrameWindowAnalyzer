#include "sim/search_internal.hpp"

#include <algorithm>

namespace sim::search_internal {

// Diversity-preserving beam pruning: 25% of the beam slots are reserved for
// region-diverse nodes (one per spatial bucket) before pure-score filling.
void pruneBeam(Context& ctx, std::vector<BeamNode>& candidates, uint32_t beamWidth) {
    (void)ctx;
    if (candidates.size() <= beamWidth) return;

    std::stable_sort(candidates.begin(), candidates.end(),
        [](const BeamNode& a, const BeamNode& b) { return a.score > b.score; });

    const uint32_t reserve = std::max<uint32_t>(1, beamWidth / 4);

    // Spatial bucket key: 2 tiles of X, 2 tiles of Y.
    auto bucket = [](const BeamNode& n) {
        const int64_t bx = static_cast<int64_t>(std::floor(n.game.p1.s.x / 40.0));
        const int64_t by = static_cast<int64_t>(std::floor(n.game.p1.s.y / 40.0));
        return (bx << 20) ^ (by & 0xFFFFF);
    };

    std::vector<BeamNode> pruned;
    pruned.reserve(beamWidth);

    std::vector<int64_t> usedBuckets;
    usedBuckets.reserve(beamWidth);

    // Pass 1: one node per bucket.
    std::vector<uint32_t> taken;
    taken.reserve(beamWidth);
    for (uint32_t i = 0; i < candidates.size(); ++i) {
        if (pruned.size() >= reserve) break;
        const int64_t b = bucket(candidates[i]);
        if (std::find(usedBuckets.begin(), usedBuckets.end(), b) != usedBuckets.end()) continue;
        usedBuckets.push_back(b);
        pruned.push_back(candidates[i]);
        taken.push_back(i);  // Pass 2 must not re-add a Pass-1 pick
    }

    // Pass 2: fill with the best remaining nodes.
    for (uint32_t i = 0; i < candidates.size() && pruned.size() < beamWidth; ++i) {
        if (std::find(taken.begin(), taken.end(), i) != taken.end()) continue;
        pruned.push_back(candidates[i]);
        taken.push_back(i);
    }

    candidates = std::move(pruned);
}

} // namespace sim::search_internal
