#include "sim/world.hpp"

#include <algorithm>
#include <cmath>

namespace sim {

void World::buildSpatialIndex() {
    cells_.clear();
    const size_t n = objects.size();
    for (size_t i = 0; i < n; ++i) {
        const ObjectDef& o = objects[i];
        if (o.kind == ObjectKind::Decoration) continue;

        const int64_t x0 = static_cast<int64_t>(std::floor((static_cast<double>(o.x) - static_cast<double>(o.w) * 0.5) / kCellSize));
        const int64_t x1 = static_cast<int64_t>(std::floor((static_cast<double>(o.x) + static_cast<double>(o.w) * 0.5) / kCellSize));
        const int64_t y0 = static_cast<int64_t>(std::floor((static_cast<double>(o.y) - static_cast<double>(o.h) * 0.5) / kCellSize));
        const int64_t y1 = static_cast<int64_t>(std::floor((static_cast<double>(o.y) + static_cast<double>(o.h) * 0.5) / kCellSize));

        for (int64_t cx = x0; cx <= x1; ++cx) {
            for (int64_t cy = y0; cy <= y1; ++cy) {
                cells_[cellKey(cx, cy)].push_back(static_cast<uint32_t>(i));
            }
        }
    }
    for (auto& kv : cells_) {
        auto& v = kv.second;
        std::sort(v.begin(), v.end());
        v.erase(std::unique(v.begin(), v.end()), v.end());
    }
}

void World::queryBroadphase(const Aabb& box, SmallVec<uint32_t, 64>& out) const {
    out.clear();
    const int64_t x0 = static_cast<int64_t>(std::floor(box.min.x / kCellSize));
    const int64_t x1 = static_cast<int64_t>(std::floor(box.max.x / kCellSize));
    const int64_t y0 = static_cast<int64_t>(std::floor(box.min.y / kCellSize));
    const int64_t y1 = static_cast<int64_t>(std::floor(box.max.y / kCellSize));

    for (int64_t cx = x0; cx <= x1; ++cx) {
        for (int64_t cy = y0; cy <= y1; ++cy) {
            auto it = cells_.find(cellKey(cx, cy));
            if (it == cells_.end()) continue;
            for (uint32_t idx : it->second) {
                if (objects[idx].kind == ObjectKind::Decoration) continue;
                out.push_back(idx);
            }
        }
    }
}

void World::queryPoint(const Vec2& p, double radius, SmallVec<uint32_t, 32>& out) const {
    out.clear();
    const Aabb box{{p.x - radius, p.y - radius}, {p.x + radius, p.y + radius}};

    const int64_t x0 = static_cast<int64_t>(std::floor(box.min.x / kCellSize));
    const int64_t x1 = static_cast<int64_t>(std::floor(box.max.x / kCellSize));
    const int64_t y0 = static_cast<int64_t>(std::floor(box.min.y / kCellSize));
    const int64_t y1 = static_cast<int64_t>(std::floor(box.max.y / kCellSize));

    for (int64_t cx = x0; cx <= x1; ++cx) {
        for (int64_t cy = y0; cy <= y1; ++cy) {
            auto it = cells_.find(cellKey(cx, cy));
            if (it == cells_.end()) continue;
            for (uint32_t idx : it->second) {
                const ObjectDef& o = objects[idx];
                if (o.kind != ObjectKind::Orb && o.kind != ObjectKind::Pad &&
                    o.kind != ObjectKind::Portal && o.kind != ObjectKind::Trigger)
                    continue;
                const double rr = radius + static_cast<double>(o.w) * 0.5;
                const double dx = p.x - static_cast<double>(o.x);
                const double dy = p.y - static_cast<double>(o.y);
                if (dx * dx + dy * dy <= rr * rr) out.push_back(idx);
            }
        }
    }
}

void World::buildGroupIndex() {
    groups_.clear();
    const size_t n = objects.size();
    for (size_t i = 0; i < n; ++i) {
        for (uint16_t g : objects[i].groups) {
            groups_[static_cast<int32_t>(g)].push_back(static_cast<uint32_t>(i));
        }
    }
    for (auto& kv : groups_) {
        auto& v = kv.second;
        std::sort(v.begin(), v.end());
        v.erase(std::unique(v.begin(), v.end()), v.end());
    }
}

const std::vector<uint32_t>* World::groupMembers(int32_t group) const {
    auto it = groups_.find(group);
    if (it == groups_.end()) return nullptr;
    return &it->second;
}

void World::resetRuntime() {}

// ---------------------------------------------------------------------------
// Game
// ---------------------------------------------------------------------------
void Game::reset(const World& w) {
    world = &w;
    p1 = Player{};
    p2 = Player{};

    p1.s.x = p2.s.x = w.header.startX;
    p1.s.y = p2.s.y = w.header.startY;
    p1.s.mode = p2.s.mode = w.header.startMode;
    p1.s.speed = p2.s.speed = w.header.startSpeed;
    p1.s.gravity = p2.s.gravity = w.header.startGravity;
    p1.s.mini = p2.s.mini = w.header.startMini;
    p1.s.onGround = true;
    p2.s.onGround = true;

    effects.reset();
    effects.rng.seed(rngSeed);

    runtime.assign(w.objects.size(), ObjectRuntime{});

    tick = 0;
    completed = false;
    dead = false;
    deathTick = 0;
    deathObject = UINT32_MAX;
    prevButtons = 0;
    dualActive = w.header.dualStart;

    cameraX = w.header.startX;
    cameraY = w.header.startY;
    cameraZoom = 1.0;
    cameraStaticX = w.header.startX;
    cameraStaticY = w.header.startY;
    cameraStaticZoom = 1.0;
    endTriggerFired = false;
    stepScale = 1.0;
}

Aabb Game::finalAabb(uint32_t idx) const {
    const ObjectDef& o = world->objects[idx];
    const ObjectRuntime& r = runtime[idx];

    const double cx = static_cast<double>(o.x) + r.offset.x;
    const double cy = static_cast<double>(o.y) + r.offset.y;
    const double hw = std::fabs(static_cast<double>(o.w) * r.scaleX) * 0.5;
    const double hh = std::fabs(static_cast<double>(o.h) * r.scaleY) * 0.5;
    return Aabb{{cx - hw, cy - hh}, {cx + hw, cy + hh}};
}

Vec2 Game::finalCenter(uint32_t idx) const {
    const ObjectDef& o = world->objects[idx];
    const ObjectRuntime& r = runtime[idx];
    return {static_cast<double>(o.x) + r.offset.x, static_cast<double>(o.y) + r.offset.y};
}

} // namespace sim
