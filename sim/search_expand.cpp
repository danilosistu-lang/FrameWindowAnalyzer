#include "sim/search_internal.hpp"

namespace sim::search_internal {

// Expand every beam node by one tick using the four button combinations.
void expandBeam(Context& ctx, std::vector<BeamNode>& out) {
    out.clear();
    out.reserve(ctx.beam.size() * 4);

    for (uint32_t i = 0; i < ctx.beam.size(); ++i) {
        for (uint8_t action = 0; action < 4; ++action) {
            BeamNode child = ctx.beam[i];
            child.action = action;
            child.depth = ctx.beam[i].depth + 1;
            child.chain = std::make_shared<const ActionChain>(
                ActionChain{action,
                            ctx.beam[i].chain ? ctx.beam[i].chain->length + 1 : 1,
                            ctx.beam[i].chain});

            if (!stepTick(child.game, action)) continue;

            child.score = scoreNode(ctx, child.game, child.depth);
            out.push_back(std::move(child));
            ctx.expandedTicks.fetch_add(1, std::memory_order_relaxed);
        }
    }
}

} // namespace sim::search_internal
