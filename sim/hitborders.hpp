#pragma once

// Hitborders — 4-colour projection of a level's exact collision envelopes.
//
// Geometry is taken from the same ObjectDef data the simulator collides
// against, so what the projection draws is what the physics uses:
//
//   WHITE  #FFFFFF / node #F2F2F2
//       The player hitbox (30x30, mini 0.6x), the inner solid core (0.9x), the
//       trajectory polyline of the active macro and the click nodes.
//
//   RED    fill #E61919 / outline #FF3333
//       Lethal geometry: spikes, saws, hazard bands, end walls, and the outer
//       "snap ledge" strip of every solid (the part of the box the inner core
//       cannot stand on because GD snaps the feet to the solid top).
//
//   BLUE   fill #1A4DFF / outline #4D79FF
//       Standable surfaces: the top face of solids (gravity-aware), floors and
//       ceilings of blocks, and slope surfaces (drawn as the slope polygon with
//       the walkable side highlighted).
//
//   GREEN  fill #19CC33 / outline #4DFF66
//       Interactables: orbs, pads, portals, and collision triggers (the trigger
//       volumes of Touch/Spawn/Area triggers).
//
// Classification is pure: it reads a World (+ optionally runtime offsets from
// a Game) and produces a flat shape list, sized in world units.

#include <cstdint>
#include <string>
#include <vector>

#include "sim/world.hpp"

namespace sim {

// ---------------------------------------------------------------------------
// Palette (exact hex values from the reference overlay)
// ---------------------------------------------------------------------------
struct HitborderColor {
    uint8_t r = 0, g = 0, b = 0, a = 255;
    [[nodiscard]] uint32_t rgba() const noexcept {
        return (static_cast<uint32_t>(r) << 24) | (static_cast<uint32_t>(g) << 16) |
               (static_cast<uint32_t>(b) << 8) | a;
    }
    [[nodiscard]] uint32_t abgr() const noexcept {  // cocos2d-x CCC4F / drawNode order
        return (static_cast<uint32_t>(a) << 24) | (static_cast<uint32_t>(b) << 16) |
               (static_cast<uint32_t>(g) << 8) | r;
    }
};

inline constexpr HitborderColor kHbWhite      {0xFF, 0xFF, 0xFF, 0xFF};  // #FFFFFF
inline constexpr HitborderColor kHbWhiteNode  {0xF2, 0xF2, 0xF2, 0xFF};  // trajectory/nodes
inline constexpr HitborderColor kHbRed        {0xE6, 0x19, 0x19, 0xFF};  // #E61919
inline constexpr HitborderColor kHbRedOutline {0xFF, 0x33, 0x33, 0xFF};  // #FF3333
inline constexpr HitborderColor kHbBlue       {0x1A, 0x4D, 0xFF, 0xFF};  // #1A4DFF
inline constexpr HitborderColor kHbBlueOutline{0x4D, 0x79, 0xFF, 0xFF};  // #4D79FF
inline constexpr HitborderColor kHbGreen      {0x19, 0xCC, 0x33, 0xFF};  // #19CC33
inline constexpr HitborderColor kHbGreenOutline{0x4D, 0xFF, 0x66, 0xFF}; // #4DFF66

enum class HitborderClass : uint8_t {
    White = 0,   // hitbox / trajectory / click nodes
    Red,         // lethal
    Blue,        // standable
    Green        // interactable
};

[[nodiscard]] const char* hitborderClassName(HitborderClass c) noexcept;
[[nodiscard]] HitborderColor hitborderFill(HitborderClass c) noexcept;
[[nodiscard]] HitborderColor hitborderOutline(HitborderClass c) noexcept;

// ---------------------------------------------------------------------------
// Shapes
// ---------------------------------------------------------------------------
enum class HitborderShape : uint8_t {
    Box = 0,       // convex quad (OBB) — solids, orbs, portals, pads
    Triangle,      // spikes (3 points)
    Circle,        // saws, orbs (radius + center)
    Polyline,      // trajectory
    Point          // click node (a small cross at center)
};

struct HitborderDraw {
    HitborderClass cls = HitborderClass::White;
    HitborderShape shape = HitborderShape::Box;
    float points[8] = {0, 0, 0, 0, 0, 0, 0, 0};  // x,y pairs (up to 4)
    uint8_t pointCount = 0;
    float cx = 0.0f, cy = 0.0f;   // center (circles/points)
    float radius = 0.0f;
    float rotationDeg = 0.0f;
    int32_t objectIndex = -1;     // source object or -1 for derived shapes
    bool    outline = false;      // true = outline strip, false = filled body
    float   width = 0.0f;         // polyline thickness

    void addPoint(float x, float y) noexcept {
        if (pointCount >= 4) return;
        points[pointCount * 2 + 0] = x;
        points[pointCount * 2 + 1] = y;
        ++pointCount;
    }
};

struct HitborderOptions {
    bool includePlayer = true;       // white hitbox at the final position
    bool includeTrajectory = true;   // white polyline of the macro path
    bool includeClickNodes = true;   // white crosses at every input
    bool includeEndWall = true;      // red end wall
    bool includeSnapLedges = true;   // red snap-ledges on solids
    bool includeTriggers = true;     // green trigger volumes
    bool includeDecorations = false; // off by default (noise)
    double ledgeThickness = 4.0;     // world units of the outer snap ledge
    double clickNodeSize = 6.0;      // half-arm of the white click cross
    int32_t maxShapes = 100000;      // hard cap for pathological levels
};

struct HitborderStats {
    uint32_t white = 0, red = 0, blue = 0, green = 0;
    uint32_t total = 0;
    [[nodiscard]] uint32_t count(HitborderClass c) const noexcept {
        switch (c) {
            case HitborderClass::White: return white;
            case HitborderClass::Red:   return red;
            case HitborderClass::Blue:  return blue;
            case HitborderClass::Green: return green;
        }
        return 0;
    }
};

struct HitborderProjection {
    std::vector<HitborderDraw> shapes;
    HitborderStats stats;
    double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;  // world bounds
};

// ---------------------------------------------------------------------------
// Classification of a single object (exposed for self-tests)
// ---------------------------------------------------------------------------
enum class HitborderRole : uint8_t {
    Lethal = 0,   // -> Red
    Standable,    // -> Blue
    Interactable, // -> Green
    Decoration    // -> skipped
};

[[nodiscard]] HitborderRole classifyHitborderRole(const ObjectDef& obj) noexcept;

// Builds the full projection for a world. `player`/`trajectory`/`clickPoints`
// may be omitted (nullptr / empty) for pure level projection.
struct ClickNode {
    double x = 0.0, y = 0.0;
    double widthMs = 0.0;   // callout value drawn next to the node
    bool   down = true;
};

HitborderProjection buildHitborderProjection(
    const World& world,
    const PlayerState* player = nullptr,
    const std::vector<Vec2>* trajectory = nullptr,
    const std::vector<ClickNode>* clickPoints = nullptr,
    const HitborderOptions& opts = {});

// Convenience: project a Game (runtime offsets/scales applied) instead of a
// static World.
struct Game;
HitborderProjection buildHitborderProjectionForGame(
    const Game& game, const std::vector<Vec2>* trajectory = nullptr,
    const std::vector<ClickNode>* clickPoints = nullptr,
    const HitborderOptions& opts = {});

// Serialization for exports / debugging (CSV: class,shape,cx,cy,...).
std::string hitborderProjectionToCsv(const HitborderProjection& p);
std::string hitborderProjectionToJson(const HitborderProjection& p,
                                      const std::string& indent = "  ");

} // namespace sim
