#include "sim/triggers.hpp"
#include "sim/world.hpp"

namespace sim {

void analyzeTriggerGraph(World& w) {
    w.buildGroupIndex();

    for (const TriggerDef& t : w.triggers) {
        if (t.targetGroup <= 0) continue;
        switch (t.id) {
            case ids::kTrigMove:
            case ids::kTrigRotate:
            case ids::kTrigFollow:
            case ids::kTrigPlayerFollow:
            case ids::kTrigAdvFollow:
            case ids::kTrigAreaMove:
            case ids::kTrigAreaRotate:
            case ids::kTrigAreaScale:
            case ids::kTrigToggle:
                // Dynamic groups are already in the spatial index; their
                // runtime transforms are applied by the command stepper.
                break;
            default:
                break;
        }
    }
}

bool isMenuGroup(const World& w, int32_t group) {
    if (group <= 0) return false;
    const std::vector<uint32_t>* members = w.groupMembers(group);
    if (!members || members->empty()) return false;
    for (uint32_t idx : *members) {
        if (w.objects[idx].kind != ObjectKind::Decoration) return false;
    }
    return true;
}

} // namespace sim
