#include "sim/world.hpp"

#include <algorithm>
#include <cmath>

namespace sim {

// ---------------------------------------------------------------------------
// Slope surface projection
//   o.slopeBaseY : world Y of the surface at the object's left edge
//   o.slopeRise  : surface delta Y across the full width (negative for "\")
// ---------------------------------------------------------------------------
bool slopeSupport(const Game& g, const ObjectDef& o, double px, double halfW,
                  double& surfaceY, double& slopeOut) {
    (void)g;
    if (o.kind != ObjectKind::Slope) return false;

    const double left = static_cast<double>(o.x) - static_cast<double>(o.w) * 0.5;
    const double right = left + static_cast<double>(o.w);
    if (px + halfW < left || px - halfW > right) return false;

    const double w = std::max(1e-9, static_cast<double>(o.w));
    const double rise = static_cast<double>(o.slopeRise);
    const double t = gdClamp((px - left) / w, 0.0, 1.0);
    surfaceY = static_cast<double>(o.slopeBaseY) + rise * t;
    slopeOut = rise / w;
    return true;
}

// ---------------------------------------------------------------------------
// Ground probe
// ---------------------------------------------------------------------------
namespace {

bool probeGroundAt(const Game& g, double px, double py, double halfW, double& bestY) {
    (void)bestY;
    bool found = false;
    double best = py;

    SmallVec<uint32_t, 64> hits;
    const Aabb probe{{px - halfW, py - 40.0}, {px + halfW, py + 20.0}};
    g.world->queryBroadphase(probe, hits);

    if (g.runtime.empty()) return false;

    for (uint32_t idx : hits) {
        const ObjectDef& o = g.world->objects[idx];
        if (!o.isSolidLike()) continue;
        const ObjectRuntime& r = g.runtime[idx];
        if (!r.collidable || !r.toggled) continue;

        const Aabb box = g.finalAabb(idx);

        if (o.kind == ObjectKind::Slope) {
            double sy = 0.0, sl = 0.0;
            if (o.slopeFlipped) {
                const double left = static_cast<double>(o.x) - static_cast<double>(o.w) * 0.5;
                const double w = std::max(1e-9, static_cast<double>(o.w));
                const double rise = static_cast<double>(o.slopeRise);
                const double t = gdClamp((px - left) / w, 0.0, 1.0);
                sy = static_cast<double>(o.slopeBaseY) + rise * t;
                (void)sl;
            } else if (!slopeSupport(g, o, px, halfW, sy, sl)) {
                continue;
            }
            if (sy <= py + 0.01 && (!found || sy > best)) {
                best = sy;
                found = true;
            }
            continue;
        }

        if (box.max.y <= py + 0.01 && box.min.y > py - 60.0) {
            if (!found || box.max.y > best) {
                best = box.max.y;
                found = true;
            }
        }
    }
    return found;
}

} // namespace

bool groundCheck(const Game& g, const Player& pl, double& supportYOut) {
    const double halfW = pl.hitboxSize() * 0.5 * 0.9;
    return probeGroundAt(g, pl.s.x, pl.s.y, halfW, supportYOut);
}

} // namespace sim
