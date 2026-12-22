#pragma once

// In-game Hitborders projection: a CCDrawNode that paints the four-colour
// collision envelope set produced by sim::buildHitborderProjection() over the
// live PlayLayer, plus the F1 menu's toggle + opacity slider plumbing.

#include <Geode/Geode.hpp>
#include <cocos2d.h>

#include "sim/hitborders.hpp"
#include "sim/world.hpp"

namespace fwa {

class HitborderView : public cocos2d::CCNode {
public:
    static HitborderView* create();
    bool init() override;

    // Parent the view to a running layer (call on PlayLayer enter).
    void attachToLayer(GJBaseGameLayer* layer);
    void detachFromLayer();

    // Rebuild the shape list from the current world / macro trajectory.
    void setScene(const sim::World& world, const sim::PlayerState* player,
                  const std::vector<sim::Vec2>* trajectory,
                  const std::vector<sim::ClickNode>* clicks);

    // 0 = gameplay fully visible, 1 = only the projection on a dark plate.
    void setBackgroundDim(float opacity);
    [[nodiscard]] float backgroundDim() const { return dim_; }

    void setProjectionVisible(bool visible);
    [[nodiscard]] bool projectionVisible() const { return visible_; }
    void toggle();

    // Selection of which colour layers are drawn (all on by default).
    void setLayerEnabled(sim::HitborderClass cls, bool enabled);
    [[nodiscard]] bool layerEnabled(sim::HitborderClass cls) const;

    [[nodiscard]] const sim::HitborderStats& stats() const { return projection_.stats; }

private:
    void rebuild();
    static cocos2d::ccColor4F toCcColor(const sim::HitborderColor& c, float alpha);

    GJBaseGameLayer* layer_ = nullptr;
    cocos2d::CCDrawNode* draw_ = nullptr;
    cocos2d::CCLayerColor* dimmer_ = nullptr;

    sim::HitborderProjection projection_;
    sim::HitborderOptions options_;
    bool visible_ = false;
    float dim_ = 0.45f;
    bool layers_[4] = {true, true, true, true};
};

// Process-wide instance managed by main.cpp (F8 / F1 menu).
extern HitborderView* g_hitborders;

} // namespace fwa
