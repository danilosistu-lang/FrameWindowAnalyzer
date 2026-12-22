#include "sim/triggers.hpp"
#include "sim/world.hpp"

#include <algorithm>

namespace sim {

uint64_t EffectState::computeHash() const {
    if (hashValid) return stateHash;

    uint64_t h = kFnvOffset;
    for (const auto& kv : items) {
        h = fnv1a(h, static_cast<uint64_t>(kv.first));
        // Quantize item value to avoid FP noise in the hash (1/1000 precision).
        h = fnv1a(h, static_cast<uint64_t>(static_cast<int64_t>(kv.second * 1000.0)));
    }
    h = fnv1a(h, static_cast<uint64_t>(commands.size()));
    for (const auto& c : commands) {
        h = fnv1a(h, static_cast<uint64_t>(c.targetGroup));
        h = fnv1a(h, static_cast<uint64_t>(static_cast<int64_t>(c.elapsed * 100.0)));
        h ^= static_cast<uint64_t>(static_cast<uint32_t>(c.active));
    }
    h = fnv1a(h, static_cast<uint64_t>(spawns.size()));
    h = fnv1a(h, static_cast<uint64_t>(rng.state));
    h = fnv1a(h, static_cast<uint64_t>(static_cast<int64_t>(timeWarp * 1000.0)));

    stateHash = h;
    hashValid = true;
    return h;
}

double EffectState::getItem(int32_t id, double fallback) const {
    auto it = items.find(id);
    return it == items.end() ? fallback : it->second;
}

void EffectState::setItem(int32_t id, double v) {
    items[id] = v;
    invalidateHash();
}

void EffectState::addItem(int32_t id, double delta) {
    items[id] = getItem(id) + delta;
    invalidateHash();
}

void EffectState::addCommand(MoveCommand cmd) {
    commands.push_back(std::move(cmd));
    invalidateHash();
}

void EffectState::removeCommandsForGroup(int32_t group, bool pause) {
    for (auto& c : commands) {
        if (c.targetGroup != group) continue;
        if (pause) {
            c.active = false;
        } else {
            c.elapsed = c.duration; // snap to end
            c.active = false;
        }
    }
    invalidateHash();
}

void EffectState::resumeCommandsForGroup(int32_t group) {
    for (auto& c : commands) {
        if (c.targetGroup == group && c.elapsed < c.duration) c.active = true;
    }
    invalidateHash();
}

void EffectState::reset() {
    items.clear();
    commands.clear();
    spawns.clear();
    timeWarp = 1.0;
    rng.seed(1u);
    invalidateHash();
}

} // namespace sim
