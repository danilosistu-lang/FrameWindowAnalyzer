#pragma once

#include <algorithm>
#include <cstring>

#include <Geode/Geode.hpp>

namespace fwa::ui {

using namespace geode::prelude;

inline cocos2d::CCSize fitPopupSize(float maxWidth, float maxHeight) {
    const auto window = cocos2d::CCDirector::get()->getWinSize();
    return cocos2d::CCSize{
        std::min(maxWidth, std::max(1.0f, window.width - 24.0f)),
        std::min(maxHeight, std::max(1.0f, window.height - 24.0f)),
    };
}

// Give each FWA popup the same restrained black panel, double outline, and
// cyan rule. Popup::init already sizes the menu to the layer; the explicit
// centre anchor/position keeps local button coordinates aligned with labels.
inline void stylePopup(cocos2d::CCLayer* layer, cocos2d::CCMenu* menu,
                       cocos2d::CCSize size) {
    if (menu) {
        menu->setContentSize(size);
        menu->setAnchorPoint(cocos2d::CCPoint{0.5f, 0.5f});
        menu->setPosition(size / 2.0f);
    }

    if (!layer) return;
    auto* frame = cocos2d::CCDrawNode::create();
    if (!frame) return;

    const float inset = 3.0f;
    frame->drawRect(
        cocos2d::CCRect{inset, inset, size.width - inset * 2.0f,
                        size.height - inset * 2.0f},
        cocos2d::ccColor4F{0.012f, 0.016f, 0.023f, 0.985f}, 1.5f,
        cocos2d::ccColor4F{0.82f, 0.88f, 0.96f, 1.0f});
    frame->drawRect(
        cocos2d::CCRect{8.0f, 8.0f, size.width - 16.0f, size.height - 16.0f},
        cocos2d::ccColor4F{0.0f, 0.0f, 0.0f, 0.0f}, 0.65f,
        cocos2d::ccColor4F{0.20f, 0.25f, 0.32f, 0.82f});
    frame->drawSegment(
        cocos2d::CCPoint{14.0f, size.height - 44.0f},
        cocos2d::CCPoint{size.width - 14.0f, size.height - 44.0f}, 1.0f,
        cocos2d::ccColor4F{0.22f, 0.78f, 1.0f, 0.95f});
    layer->addChild(frame, -100);
}

inline cocos2d::CCNode* buttonVisual(const char* text, float width, float height,
                                     bool selected, bool accent = false) {
    auto* body = cocos2d::CCNode::create();
    if (!body) return nullptr;
    body->setContentSize(cocos2d::CCSize{width, height});

    auto* shape = cocos2d::CCDrawNode::create();
    if (shape) {
        const auto fill = selected
            ? cocos2d::ccColor4F{0.035f, 0.085f, 0.11f, 0.99f}
            : cocos2d::ccColor4F{0.018f, 0.023f, 0.032f, 0.99f};
        const auto line = (selected || accent)
            ? cocos2d::ccColor4F{0.32f, 0.82f, 1.0f, 1.0f}
            : cocos2d::ccColor4F{0.68f, 0.75f, 0.84f, 0.96f};
        shape->drawRect(cocos2d::CCRect{0.5f, 0.5f, width - 1.0f, height - 1.0f},
                        fill, selected ? 1.6f : 1.0f, line);
        if (accent) {
            shape->drawRect(cocos2d::CCRect{2.0f, 3.0f, 2.0f, height - 6.0f},
                            cocos2d::ccColor4F{0.22f, 0.78f, 1.0f, 1.0f}, 0.0f,
                            cocos2d::ccColor4F{0.22f, 0.78f, 1.0f, 0.0f});
        }
        body->addChild(shape, 0);
    }

    if (text) {
        auto* label = cocos2d::CCLabelBMFont::create(text, "bigFont.fnt");
        if (label) {
            const auto length = std::strlen(text);
            const float scale = length > 17 ? 0.235f
                               : length > 13 ? 0.265f
                               : length > 10 ? 0.29f
                                             : 0.32f;
            label->setScale(scale);
            label->setPosition(cocos2d::CCPoint{width * 0.5f, height * 0.5f});
            label->setColor(selected ? cocos2d::ccColor3B{255, 255, 255}
                                     : cocos2d::ccColor3B{230, 237, 246});
            body->addChild(label, 1);
        }
    }
    return body;
}

inline CCMenuItemSpriteExtra* addOutlinedButton(
    cocos2d::CCMenu* menu, cocos2d::CCObject* target,
    cocos2d::SEL_MenuHandler callback, const char* text,
    cocos2d::CCPoint position, float width, float height, bool accent = false) {
    if (!menu) return nullptr;
    auto* normal = buttonVisual(text, width, height, false, accent);
    auto* selected = buttonVisual(text, width, height, true, true);
    if (!normal || !selected) return nullptr;
    auto* item = CCMenuItemSpriteExtra::create(normal, selected, target, callback);
    if (!item) return nullptr;
    item->setPosition(position);
    menu->addChild(item);
    return item;
}

} // namespace fwa::ui
