#include "hitborder_view.hpp"
#include "settings.hpp"

namespace fwa {

HitborderView* g_hitborders = nullptr;

using namespace geode::prelude;

HitborderView* HitborderView::create() {
    auto* ret = new HitborderView();
    if (ret && ret->init()) {
        ret->autorelease();
        return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
}

bool HitborderView::init() {
    if (!CCNode::init()) return false;

    // Dim plate sits below the projection strokes.
    dimmer_ = cocos2d::CCLayerColor::create(cocos2d::_ccColor4B{0, 0, 0, 0});
    if (dimmer_) {
        dimmer_->setContentSize(cocos2d::CCDirector::sharedDirector()->getWinSize());
        dimmer_->setAnchorPoint({0.0f, 0.0f});
        addChild(dimmer_, 0);
    }

    draw_ = cocos2d::CCDrawNode::create();
    if (draw_) addChild(draw_, 1);

    dim_ = Settings::get().hitbordersOpacity();
    visible_ = Settings::get().hitbordersEnabled();
    setBackgroundDim(dim_);
    return true;
}

cocos2d::ccColor4F HitborderView::toCcColor(const sim::HitborderColor& c, float alpha) {
    return cocos2d::ccColor4F{
        static_cast<GLfloat>(c.r) / 255.0f,
        static_cast<GLfloat>(c.g) / 255.0f,
        static_cast<GLfloat>(c.b) / 255.0f,
        alpha};
}

void HitborderView::attachToLayer(GJBaseGameLayer* layer) {
    if (!layer) return;
    layer_ = layer;
    // CCNode parenting: the world-space projection is added to the game layer so
    // it follows the camera exactly like a decoration object.
    if (getParent() != layer) {
        removeFromParent();
        layer->addChild(this, 999);
    }
    rebuild();
}

void HitborderView::detachFromLayer() {
    removeFromParent();
    layer_ = nullptr;
}

void HitborderView::setScene(const sim::World& world, const sim::PlayerState* player,
                             const std::vector<sim::Vec2>* trajectory,
                             const std::vector<sim::ClickNode>* clicks) {
    projection_ = sim::buildHitborderProjection(world, player, trajectory, clicks, options_);
    rebuild();
}

void HitborderView::setBackgroundDim(float opacity) {
    dim_ = std::clamp(opacity, 0.0f, 1.0f);
    if (dimmer_) {
        // 100% dim uses the reference near-black plate; 0% is fully clear.
        const GLubyte a = static_cast<GLubyte>(std::lround(dim_ * 235.0f));
        dimmer_->setColor(cocos2d::ccColor3B{12, 10, 20});
        dimmer_->setOpacity(a);
        dimmer_->setVisible(visible_ && a > 0);
    }
}

void HitborderView::setProjectionVisible(bool visible) {
    visible_ = visible;
    setVisible(visible);
    if (dimmer_) dimmer_->setVisible(visible && dim_ > 0.0f);
    Settings::get().setHitbordersEnabled(visible);
}

void HitborderView::toggle() {
    setProjectionVisible(!visible_);
    Notification::create(visible_ ? "FWA: hitborders ON (F8)"
                                  : "FWA: hitborders OFF (F8)",
                         NotificationIcon::Info)
        ->show();
}

void HitborderView::setLayerEnabled(sim::HitborderClass cls, bool enabled) {
    layers_[static_cast<size_t>(cls)] = enabled;
    rebuild();
}

bool HitborderView::layerEnabled(sim::HitborderClass cls) const {
    return layers_[static_cast<size_t>(cls)];
}

void HitborderView::rebuild() {
    if (!draw_) return;
    draw_->clear();

    if (!visible_) return;

    // Projection strokes are emitted in world space; the projection places
    // origin at the world start so no additional transform is needed here.
    for (const sim::HitborderDraw& d : projection_.shapes) {
        if (!layers_[static_cast<size_t>(d.cls)]) continue;

        const sim::HitborderColor fill = sim::hitborderFill(d.cls);
        const sim::HitborderColor line = sim::hitborderOutline(d.cls);
        const cocos2d::ccColor4F fillC = toCcColor(fill, d.outline ? 0.0f : 0.55f);
        const cocos2d::ccColor4F lineC = toCcColor(line, 0.95f);

        switch (d.shape) {
            case sim::HitborderShape::Box:
            case sim::HitborderShape::Triangle: {
                if (d.pointCount < 3) break;
                cocos2d::CCPoint pts[4];
                for (uint8_t i = 0; i < d.pointCount; ++i) {
                    pts[i] = cocos2d::CCPoint{d.points[i * 2], d.points[i * 2 + 1]};
                }
                const bool quad = d.pointCount == 4;
                if (quad) {
                    // Solid tops stay translucent so gameplay remains readable;
                    // hazards read as filled plates.
                    draw_->drawPolygon(pts, 4, fillC, 1.5f, lineC);
                } else {
                    cocos2d::CCPoint tri[3] = {pts[0], pts[1], pts[2]};
                    draw_->drawPolygon(tri, 3, fillC, 1.5f, lineC);
                }
                break;
            }
            case sim::HitborderShape::Circle: {
                draw_->drawCircle(cocos2d::CCPoint{d.cx, d.cy}, d.radius,
                                  fillC, 2.0f, lineC, 24);
                break;
            }
            case sim::HitborderShape::Polyline: {
                for (uint8_t i = 0; i + 1 < d.pointCount; ++i) {
                    draw_->drawSegment(
                        cocos2d::CCPoint{d.points[i * 2], d.points[i * 2 + 1]},
                        cocos2d::CCPoint{d.points[(i + 1) * 2], d.points[(i + 1) * 2 + 1]},
                        std::max(0.75f, d.width * 0.5f), lineC);
                }
                break;
            }
            case sim::HitborderShape::Point: {
                const float arm = d.radius;
                draw_->drawSegment(CCPoint{d.cx - arm, d.cy}, CCPoint{d.cx + arm, d.cy},
                                   1.2f, lineC);
                draw_->drawSegment(CCPoint{d.cx, d.cy - arm}, CCPoint{d.cx, d.cy + arm},
                                   1.2f, lineC);
                break;
            }
        }
    }
}

} // namespace fwa
