#include "sim/search_internal.hpp"

namespace sim::search_internal {

bool tryInsertSeen(Context& ctx, const Game& g) {
    const StateKey key = quantize(g);
    auto [it, inserted] = ctx.seen.insert(key);
    (void)it;

    // Bound the memo table; clear periodically to keep memory flat.
    if (ctx.seen.size() > 2'000'000) ctx.seen.clear();
    return inserted;
}

void clearSeen(Context& ctx) {
    ctx.seen.clear();
}

} // namespace sim::search_internal
