#include "sim/hitborders.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace sim {

// ---------------------------------------------------------------------------
// Palette / names
// ---------------------------------------------------------------------------
const char* hitborderClassName(HitborderClass c) noexcept {
    switch (c) {
        case HitborderClass::White: return "White";
        case HitborderClass::Red:   return "Red";
        case HitborderClass::Blue:  return "Blue";
        case HitborderClass::Green: return "Green";
    }
    return "?";
}

HitborderColor hitborderFill(HitborderClass c) noexcept {
    switch (c) {
        case HitborderClass::White: return kHbWhite;
        case HitborderClass::Red:   return kHbRed;
        case HitborderClass::Blue:  return kHbBlue;
        case HitborderClass::Green: return kHbGreen;
    }
    return kHbWhite;
}

HitborderColor hitborderOutline(HitborderClass c) noexcept {
    switch (c) {
        case HitborderClass::White: return kHbWhiteNode;
        case HitborderClass::Red:   return kHbRedOutline;
        case HitborderClass::Blue:  return kHbBlueOutline;
        case HitborderClass::Green: return kHbGreenOutline;
    }
    return kHbWhite;
}

// ---------------------------------------------------------------------------
// Single-object classification
// ---------------------------------------------------------------------------
HitborderRole classifyHitborderRole(const ObjectDef& obj) noexcept {
    switch (obj.kind) {
        case ObjectKind::Hazard:   return HitborderRole::Lethal;
        case ObjectKind::EndWall:  return HitborderRole::Lethal;
        case ObjectKind::Solid:    return HitborderRole::Standable;
        case ObjectKind::Slope:    return HitborderRole::Standable;
        case ObjectKind::Orb:      return HitborderRole::Interactable;
        case ObjectKind::Pad:      return HitborderRole::Interactable;
        case ObjectKind::Portal:   return HitborderRole::Interactable;
        case ObjectKind::Trigger:
            // Only collision-bearing triggers get drawn; timers etc. do not
            // occupy space and would drown the projection in noise.
            return HitborderRole::Interactable;
        case ObjectKind::Decoration: return HitborderRole::Decoration;
    }
    return HitborderRole::Decoration;
}

namespace {

constexpr double kDegToRad = 3.14159265358979323846 / 180.0;

HitborderDraw makeBox(float cx, float cy, float w, float h, float rotDeg,
                      HitborderClass cls, int32_t objectIndex, bool outline,
                      float shrink = 0.0f) {
    HitborderDraw d;
    d.cls = cls;
    d.shape = HitborderShape::Box;
    d.cx = cx;
    d.cy = cy;
    d.rotationDeg = rotDeg;
    d.objectIndex = objectIndex;
    d.outline = outline;

    const float hw = std::max(0.0f, w * 0.5f - shrink);
    const float hh = std::max(0.0f, h * 0.5f - shrink);
    const double a = static_cast<double>(rotDeg) * kDegToRad;
    const double c = std::cos(a), s = std::sin(a);
    const float lx[4] = {-hw, hw, hw, -hw};
    const float ly[4] = {-hh, -hh, hh, hh};
    for (int i = 0; i < 4; ++i) {
        d.addPoint(static_cast<float>(cx + lx[i] * c - ly[i] * s),
                   static_cast<float>(cy + lx[i] * s + ly[i] * c));
    }
    return d;
}

HitborderDraw makeRect(float x0, float y0, float x1, float y1,
                       HitborderClass cls, int32_t objectIndex, bool outline) {
    HitborderDraw d;
    d.cls = cls;
    d.shape = HitborderShape::Box;
    d.cx = (x0 + x1) * 0.5f;
    d.cy = (y0 + y1) * 0.5f;
    d.objectIndex = objectIndex;
    d.outline = outline;
    d.addPoint(x0, y0);
    d.addPoint(x1, y0);
    d.addPoint(x1, y1);
    d.addPoint(x0, y1);
    return d;
}

HitborderDraw makeTriangle(float x0, float y0, float x1, float y1,
                           float x2, float y2, HitborderClass cls,
                           int32_t objectIndex) {
    HitborderDraw d;
    d.cls = cls;
    d.shape = HitborderShape::Triangle;
    d.cx = (x0 + x1 + x2) / 3.0f;
    d.cy = (y0 + y1 + y2) / 3.0f;
    d.objectIndex = objectIndex;
    d.addPoint(x0, y0);
    d.addPoint(x1, y1);
    d.addPoint(x2, y2);
    return d;
}

HitborderDraw makeCircle(float cx, float cy, float r, HitborderClass cls,
                         int32_t objectIndex) {
    HitborderDraw d;
    d.cls = cls;
    d.shape = HitborderShape::Circle;
    d.cx = cx;
    d.cy = cy;
    d.radius = r;
    d.objectIndex = objectIndex;
    return d;
}

void addSolidShapes(const ObjectDef& o, int32_t idx, const HitborderOptions& opts,
                    const Aabb& box, HitborderProjection& out) {
    // Body of the solid: blue filled quad.
    out.shapes.push_back(makeBox(static_cast<float>(box.center().x),
                                 static_cast<float>(box.center().y),
                                 static_cast<float>(box.max.x - box.min.x),
                                 static_cast<float>(box.max.y - box.min.y),
                                 o.rotation, HitborderClass::Blue, idx, false));

    const double h = box.max.y - box.min.y;
    if (h <= 0.0) return;

    // Snap ledges: the solid's own top/bottom faces are where GD snaps the
    // feet; the strip just inside is unreachable-by-core and lethal to the
    // approach, so it is drawn red on top of the blue body.
    if (opts.includeSnapLedges) {
        const double t = std::min(opts.ledgeThickness, h);
        out.shapes.push_back(makeRect(static_cast<float>(box.min.x),
                                      static_cast<float>(box.max.y - t),
                                      static_cast<float>(box.max.x),
                                      static_cast<float>(box.max.y),
                                      HitborderClass::Red, idx, true));
        out.shapes.push_back(makeRect(static_cast<float>(box.min.x),
                                      static_cast<float>(box.min.y),
                                      static_cast<float>(box.max.x),
                                      static_cast<float>(box.min.y + t),
                                      HitborderClass::Red, idx, true));
    }

    // Standable top face (white-hot edge, drawn as a thin blue outline band to
    // stay inside the palette).
    out.shapes.push_back(makeRect(static_cast<float>(box.min.x),
                                  static_cast<float>(box.max.y - 1.5),
                                  static_cast<float>(box.max.x),
                                  static_cast<float>(box.max.y),
                                  HitborderClass::Blue, idx, true));
}

void addSlopeShapes(const ObjectDef& o, int32_t idx, const Aabb& box,
                    HitborderProjection& out) {
    const double w = box.max.x - box.min.x;
    const double h = box.max.y - box.min.y;
    const double x0 = box.min.x, x1 = box.max.x;
    const double yb = static_cast<double>(o.slopeBaseY);
    const double rise = static_cast<double>(o.slopeRise);
    const bool flipped = o.slopeFlipped;

    // Slope surface: from (x0, yb) to (x1, yb + rise) for "/", mirrored for "\".
    const double ya = flipped ? yb + rise : yb;
    const double yc = flipped ? yb : yb + rise;

    out.shapes.push_back(makeTriangle(static_cast<float>(x0), static_cast<float>(ya),
                                      static_cast<float>(x1), static_cast<float>(yc),
                                      static_cast<float>(x0), static_cast<float>(yb - h * 0.5),
                                      HitborderClass::Blue, idx));

    // The walkable surface as a thin band (blue outline).
    HitborderDraw surf;
    surf.cls = HitborderClass::Blue;
    surf.shape = HitborderShape::Polyline;
    surf.objectIndex = idx;
    surf.outline = true;
    surf.width = 2.0f;
    surf.cx = static_cast<float>((x0 + x1) * 0.5);
    surf.cy = static_cast<float>((ya + yc) * 0.5);
    surf.addPoint(static_cast<float>(x0), static_cast<float>(ya));
    surf.addPoint(static_cast<float>(x1), static_cast<float>(yc));
    out.shapes.push_back(surf);

    (void)w;
}

void addHazardShapes(const ObjectDef& o, int32_t idx, const Aabb& box,
                     HitborderProjection& out) {
    const double cx = box.center().x;
    const double cy = box.center().y;
    const double w = box.max.x - box.min.x;
    const double h = box.max.y - box.min.y;

    if (o.hazardShape == 1) {  // saw
        const double r = o.hazardRadius > 0.0f ? static_cast<double>(o.hazardRadius)
                                               : std::max(w, h) * 0.5;
        out.shapes.push_back(makeCircle(static_cast<float>(cx), static_cast<float>(cy),
                                        static_cast<float>(r), HitborderClass::Red, idx));
        return;
    }
    if (o.hazardShape == 2) {  // rectangular band
        out.shapes.push_back(makeBox(static_cast<float>(cx), static_cast<float>(cy),
                                     static_cast<float>(w), static_cast<float>(h),
                                     o.rotation, HitborderClass::Red, idx, false));
        return;
    }

    // Triangle spike. The collision test builds the triangle from the AABB:
    // base at box bottom, apex at top, flipping for 180-degree rotation. The
    // spike is drawn exactly like that test.
    const double bw = w * 0.5;
    const bool flipped = static_cast<int32_t>(o.rotation) % 180 == 0 ? false : true;
    if (!flipped) {
        out.shapes.push_back(makeTriangle(
            static_cast<float>(cx - bw), static_cast<float>(box.min.y),
            static_cast<float>(cx + bw), static_cast<float>(box.min.y),
            static_cast<float>(cx), static_cast<float>(box.max.y),
            HitborderClass::Red, idx));
    } else {
        out.shapes.push_back(makeTriangle(
            static_cast<float>(cx - bw), static_cast<float>(box.max.y),
            static_cast<float>(cx + bw), static_cast<float>(box.max.y),
            static_cast<float>(cx), static_cast<float>(box.min.y),
            HitborderClass::Red, idx));
    }
}

void addInteractableShapes(const ObjectDef& o, int32_t idx, const Aabb& box,
                           const HitborderOptions& opts, HitborderProjection& out) {
    if (o.kind == ObjectKind::Trigger && !opts.includeTriggers) return;

    const double cx = box.center().x;
    const double cy = box.center().y;
    const double w = std::max(1.0, box.max.x - box.min.x);
    const double h = std::max(1.0, box.max.y - box.min.y);

    if (o.kind == ObjectKind::Orb) {
        // Orbs use a fixed activation radius; the object box is already that
        // size in the sim world, so a circle is the honest shape.
        out.shapes.push_back(makeCircle(static_cast<float>(cx), static_cast<float>(cy),
                                        static_cast<float>(std::max(w, h) * 0.5),
                                        HitborderClass::Green, idx));
        return;
    }
    if (o.kind == ObjectKind::Pad) {
        // Pads are flat: box hugging the bottom edge.
        const double ph = std::max(4.0, h * 0.25);
        out.shapes.push_back(makeRect(static_cast<float>(box.min.x),
                                      static_cast<float>(box.max.y - ph),
                                      static_cast<float>(box.max.x),
                                      static_cast<float>(box.max.y),
                                      HitborderClass::Green, idx, false));
        return;
    }
    out.shapes.push_back(makeBox(static_cast<float>(cx), static_cast<float>(cy),
                                 static_cast<float>(w), static_cast<float>(h),
                                 o.rotation, HitborderClass::Green, idx, false));
}

HitborderDraw makePoint(float cx, float cy, float arm, HitborderClass cls,
                        int32_t objectIndex) {
    HitborderDraw d;
    d.cls = cls;
    d.shape = HitborderShape::Point;
    d.cx = cx;
    d.cy = cy;
    d.radius = arm;
    d.objectIndex = objectIndex;
    return d;
}

void accumulateStats(HitborderProjection& p) {
    HitborderStats s;
    for (const HitborderDraw& d : p.shapes) {
        ++s.total;
        switch (d.cls) {
            case HitborderClass::White: ++s.white; break;
            case HitborderClass::Red:   ++s.red;   break;
            case HitborderClass::Blue:  ++s.blue;  break;
            case HitborderClass::Green: ++s.green; break;
        }
    }
    p.stats = s;
}

void updateBounds(HitborderProjection& p, const std::vector<HitborderDraw>& shapes) {
    bool first = true;
    for (const HitborderDraw& d : shapes) {
        for (uint8_t i = 0; i < d.pointCount; ++i) {
            const double x = d.points[i * 2], y = d.points[i * 2 + 1];
            if (first) { p.minX = p.maxX = x; p.minY = p.maxY = y; first = false; }
            p.minX = std::min(p.minX, x); p.maxX = std::max(p.maxX, x);
            p.minY = std::min(p.minY, y); p.maxY = std::max(p.maxY, y);
        }
        if (d.shape == HitborderShape::Circle || d.shape == HitborderShape::Point) {
            const double x0 = d.cx - d.radius, x1 = d.cx + d.radius;
            const double y0 = d.cy - d.radius, y1 = d.cy + d.radius;
            if (first) { p.minX = x0; p.maxX = x1; p.minY = y0; p.maxY = y1; first = false; }
            p.minX = std::min(p.minX, x0); p.maxX = std::max(p.maxX, x1);
            p.minY = std::min(p.minY, y0); p.maxY = std::max(p.maxY, y1);
        }
    }
}

} // namespace

// ---------------------------------------------------------------------------
// World projection
// ---------------------------------------------------------------------------
HitborderProjection buildHitborderProjection(
    const World& world,
    const PlayerState* player,
    const std::vector<Vec2>* trajectory,
    const std::vector<ClickNode>* clickPoints,
    const HitborderOptions& opts) {
    HitborderProjection out;
    out.shapes.reserve(std::min<size_t>(world.objects.size() + 64,
                                        static_cast<size_t>(std::max(opts.maxShapes, 0))));

    auto push = [&](HitborderDraw& d) {
        if (static_cast<int32_t>(out.shapes.size()) >= opts.maxShapes) return;
        out.shapes.push_back(std::move(d));
    };

    for (size_t i = 0; i < world.objects.size(); ++i) {
        if (static_cast<int32_t>(out.shapes.size()) >= opts.maxShapes) break;
        const ObjectDef& o = world.objects[i];
        const Aabb box = Aabb{{o.x - std::fabs(o.w) * 0.5, o.y - std::fabs(o.h) * 0.5},
                              {o.x + std::fabs(o.w) * 0.5, o.y + std::fabs(o.h) * 0.5}};
        const int32_t idx = static_cast<int32_t>(i);

        switch (classifyHitborderRole(o)) {
            case HitborderRole::Lethal: {
                if (o.kind == ObjectKind::EndWall) {
                    if (!opts.includeEndWall) break;
                    HitborderDraw d = makeBox(static_cast<float>(box.center().x),
                                              static_cast<float>(box.center().y),
                                              static_cast<float>(box.max.x - box.min.x),
                                              static_cast<float>(box.max.y - box.min.y),
                                              o.rotation, HitborderClass::Red, idx, false);
                    push(d);
                } else {
                    addHazardShapes(o, idx, box, out);
                }
                break;
            }
            case HitborderRole::Standable: {
                if (o.kind == ObjectKind::Slope) addSlopeShapes(o, idx, box, out);
                else addSolidShapes(o, idx, opts, box, out);
                break;
            }
            case HitborderRole::Interactable:
                addInteractableShapes(o, idx, box, opts, out);
                break;
            case HitborderRole::Decoration:
                if (opts.includeDecorations) {
                    switch (o.kind) {
                        case ObjectKind::Decoration:
                        default: {
                            HitborderDraw d = makeBox(
                                static_cast<float>(box.center().x),
                                static_cast<float>(box.center().y),
                                static_cast<float>(box.max.x - box.min.x),
                                static_cast<float>(box.max.y - box.min.y),
                                o.rotation, HitborderClass::White, idx, false);
                            push(d);
                            break;
                        }
                    }
                }
                break;
        }
    }

    // Player hitbox: white outer box + white inner core (0.9x).
    if (opts.includePlayer && player) {
        const double size = player->mini ? kPlayerSize * kMiniScale : kPlayerSize;
        HitborderDraw outer = makeBox(static_cast<float>(player->x),
                                      static_cast<float>(player->y),
                                      static_cast<float>(size), static_cast<float>(size),
                                      0.0f, HitborderClass::White, -1, false);
        push(outer);
        HitborderDraw inner = makeBox(static_cast<float>(player->x),
                                      static_cast<float>(player->y),
                                      static_cast<float>(size * kHitboxInner),
                                      static_cast<float>(size * kHitboxInner),
                                      0.0f, HitborderClass::White, -1, true);
        push(inner);
    }

    // Trajectory polyline.
    if (opts.includeTrajectory && trajectory && !trajectory->empty()) {
        HitborderDraw d;
        d.cls = HitborderClass::White;
        d.shape = HitborderShape::Polyline;
        d.objectIndex = -1;
        d.width = 1.5f;
        // Polyline point capacity is 4 in HitborderDraw (quad-capable); for a
        // full trajectory we emit chunks of up to 4 points so long paths stay
        // representable without a second vector type.
        std::vector<Vec2> pts = *trajectory;
        for (size_t start = 0; start + 1 < pts.size(); start += 3) {
            HitborderDraw seg = d;
            const size_t end = std::min(pts.size(), start + 4);
            for (size_t k = start; k < end; ++k) {
                seg.addPoint(static_cast<float>(pts[k].x), static_cast<float>(pts[k].y));
            }
            if (static_cast<int32_t>(out.shapes.size()) >= opts.maxShapes) break;
            out.shapes.push_back(std::move(seg));
        }
    }

    // Click nodes.
    if (opts.includeClickNodes && clickPoints) {
        for (const ClickNode& c : *clickPoints) {
            if (static_cast<int32_t>(out.shapes.size()) >= opts.maxShapes) break;
            out.shapes.push_back(makePoint(static_cast<float>(c.x), static_cast<float>(c.y),
                                           static_cast<float>(opts.clickNodeSize),
                                           HitborderClass::White, -1));
        }
    }

    accumulateStats(out);
    updateBounds(out, out.shapes);
    return out;
}

// ---------------------------------------------------------------------------
// Game projection (runtime offsets applied)
// ---------------------------------------------------------------------------
HitborderProjection buildHitborderProjectionForGame(
    const Game& game, const std::vector<Vec2>* trajectory,
    const std::vector<ClickNode>* clickPoints, const HitborderOptions& opts) {
    if (!game.world) return {};
    // Runtime transforms change object boxes; the static classification and
    // shape logic is shared, so build from the world and then re-project the
    // boxes that have runtime offsets.
    HitborderProjection out =
        buildHitborderProjection(*game.world, &game.p1.s, trajectory, clickPoints, opts);

    // Apply scale/offset to every shape that references an object.
    for (HitborderDraw& d : out.shapes) {
        if (d.objectIndex < 0) continue;
        const size_t oi = static_cast<size_t>(d.objectIndex);
        if (oi >= game.runtime.size()) continue;
        const ObjectRuntime& r = game.runtime[oi];
        const ObjectDef& o = game.world->objects[oi];
        const double sx = std::fabs(r.scaleX);
        const double sy = std::fabs(r.scaleY);
        if (sx != 1.0 || sy != 1.0 || r.offset.x != 0.0 || r.offset.y != 0.0) {
            const double baseX = o.x, baseY = o.y;
            for (uint8_t i = 0; i < d.pointCount; ++i) {
                d.points[i * 2] = static_cast<float>(
                    (d.points[i * 2] - baseX) * sx + baseX + r.offset.x);
                d.points[i * 2 + 1] = static_cast<float>(
                    (d.points[i * 2 + 1] - baseY) * sy + baseY + r.offset.y);
            }
            d.cx = static_cast<float>((d.cx - baseX) * sx + baseX + r.offset.x);
            d.cy = static_cast<float>((d.cy - baseY) * sy + baseY + r.offset.y);
            d.radius = static_cast<float>(d.radius * std::max(sx, sy));
        }
    }
    accumulateStats(out);
    updateBounds(out, out.shapes);
    return out;
}

// ---------------------------------------------------------------------------
// Serialization
// ---------------------------------------------------------------------------
std::string hitborderProjectionToCsv(const HitborderProjection& p) {
    std::ostringstream o;
    o << "class,shape,object,cx,cy,radius,rotationDeg,pointCount,points\n";
    for (const HitborderDraw& d : p.shapes) {
        const char* shapeName = "Box";
        switch (d.shape) {
            case HitborderShape::Box: shapeName = "Box"; break;
            case HitborderShape::Triangle: shapeName = "Triangle"; break;
            case HitborderShape::Circle: shapeName = "Circle"; break;
            case HitborderShape::Polyline: shapeName = "Polyline"; break;
            case HitborderShape::Point: shapeName = "Point"; break;
        }
        o << hitborderClassName(d.cls) << ',' << shapeName << ',' << d.objectIndex << ','
          << d.cx << ',' << d.cy << ',' << d.radius << ',' << d.rotationDeg << ','
          << static_cast<int>(d.pointCount) << ",\"";
        for (uint8_t i = 0; i < d.pointCount; ++i) {
            if (i) o << ' ';
            o << d.points[i * 2] << ':' << d.points[i * 2 + 1];
        }
        o << "\"\n";
    }
    return o.str();
}

std::string hitborderProjectionToJson(const HitborderProjection& p,
                                      const std::string& indent) {
    std::ostringstream o;
    o << "{\n";
    o << indent << "\"bounds\": {\"minX\": " << p.minX << ", \"minY\": " << p.minY
      << ", \"maxX\": " << p.maxX << ", \"maxY\": " << p.maxY << "},\n";
    o << indent << "\"stats\": {\"white\": " << p.stats.white
      << ", \"red\": " << p.stats.red << ", \"blue\": " << p.stats.blue
      << ", \"green\": " << p.stats.green << ", \"total\": " << p.stats.total << "},\n";
    o << indent << "\"shapes\": [\n";
    for (size_t i = 0; i < p.shapes.size(); ++i) {
        const HitborderDraw& d = p.shapes[i];
        const char* shapeName = "Box";
        switch (d.shape) {
            case HitborderShape::Box: shapeName = "Box"; break;
            case HitborderShape::Triangle: shapeName = "Triangle"; break;
            case HitborderShape::Circle: shapeName = "Circle"; break;
            case HitborderShape::Polyline: shapeName = "Polyline"; break;
            case HitborderShape::Point: shapeName = "Point"; break;
        }
        o << indent << "  {\"class\": \"" << hitborderClassName(d.cls) << "\", \"shape\": \""
          << shapeName << "\", \"object\": " << d.objectIndex << ", \"cx\": " << d.cx
          << ", \"cy\": " << d.cy << ", \"radius\": " << d.radius
          << ", \"points\": [";
        for (uint8_t k = 0; k < d.pointCount; ++k) {
            if (k) o << ", ";
            o << '[' << d.points[k * 2] << ", " << d.points[k * 2 + 1] << ']';
        }
        o << ']' << (i + 1 < p.shapes.size() ? "},\n" : "}\n");
    }
    o << indent << "]\n}";
    return o.str();
}

} // namespace sim
