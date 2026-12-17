#include "sim/search_internal.hpp"
#include "sim/object_ids.hpp"

namespace sim::search_internal {

// Infer item/counter goals by scanning the trigger chain: instant-count and
// item-compare triggers reveal which item IDs gate progress, and the compare
// value becomes the target for that item.
void inferItemGoals(Context& ctx) {
    if (!ctx.world) return;

    for (const TriggerDef& t : ctx.world->triggers) {
        if (t.id == ids::kTrigInstantCount || t.id == ids::kTrigItemCompare ||
            t.id == ids::kTrigPickup || t.id == ids::kTrigCount) {
            if (t.itemID == 0) continue;
            const double goal = static_cast<double>(t.countValue);

            auto it = ctx.itemGoals.find(t.itemID);
            if (it == ctx.itemGoals.end()) {
                ctx.itemGoals[t.itemID] = goal;
            } else if (goal < it->second) {
                it->second = goal;
            }
        }
    }
}

} // namespace sim::search_internal
