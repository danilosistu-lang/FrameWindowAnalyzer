#include "editor.hpp"
#include "ui/theme.hpp"
#include "simplanner.hpp"
#include "engine.hpp"

#include <algorithm>
#include <cstdio>

namespace fwa {

using namespace geode::prelude;

TickEditor* TickEditor::create() {
    auto* ret = new TickEditor();
    if (ret && ret->init()) {
        ret->autorelease();
        return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
}

bool TickEditor::init() {
    const auto requestedSize = ui::fitPopupSize(360.0f, 240.0f);
    if (!Popup::init(requestedSize.width, requestedSize.height, "GJ_square01.png")) return false;
    const auto size = m_mainLayer->getContentSize();
    ui::stylePopup(m_mainLayer, m_buttonMenu, size);

    auto* title = CCLabelBMFont::create("TICK / WINDOW INSPECTOR", "bigFont.fnt");
    if (title) {
        title->setPosition({size.width * 0.5f, size.height - 23.0f});
        title->setScale(0.52f);
        title->setColor(ccColor3B{244, 248, 255});
        m_mainLayer->addChild(title, 2);
    }

    refreshLabels();
    return true;
}

void TickEditor::setContext(sim::MacroSequence macro, sim::WindowCountReport report) {
    macro_ = std::move(macro);
    report_ = std::move(report);
    cursor_ = 0;
    subStepIndex_ = 0;
    refreshLabels();
}

void TickEditor::setCursor(uint64_t tick) {
    cursor_ = tick;
    refreshLabels();
}

void TickEditor::stepCursor(int64_t deltaTicks) {
    const int64_t next = static_cast<int64_t>(cursor_) + deltaTicks;
    cursor_ = next < 0 ? 0 : static_cast<uint64_t>(next);
    refreshLabels();
}

void TickEditor::subStepScrub(int direction) {
    const uint32_t n = report_.cbfSubdivisions ? report_.cbfSubdivisions : 64;
    if (direction > 0) subStepIndex_ = (subStepIndex_ + 1) % n;
    else subStepIndex_ = (subStepIndex_ + n - 1) % n;
    refreshLabels();
}

void TickEditor::toggleInputAtCursor(bool player2) {
    // Flip the first event at the cursor tick (or insert a press).
    for (auto& e : macro_.events) {
        if (e.step == cursor_ && e.player2 == player2) {
            e.down = !e.down;
            applyEditAndRecount();
            return;
        }
    }
    sim::MacroEvent e;
    e.step = cursor_;
    e.down = true;
    e.player2 = player2;
    macro_.events.push_back(e);
    std::sort(macro_.events.begin(), macro_.events.end(),
              [](const sim::MacroEvent& a, const sim::MacroEvent& b) {
                  return a.step < b.step ||
                         (a.step == b.step && a.subStepOffset < b.subStepOffset);
              });
    applyEditAndRecount();
}

void TickEditor::applyEditAndRecount() {
    sim::WindowCountOptions opts;
    opts.maxWindowSweep = 12;
    opts.cbfSubdivisions = report_.cbfSubdivisions ? report_.cbfSubdivisions : 64;
    report_ = sim::countFrameWindows(Engine::get().world(), macro_, opts);
    refreshLabels();
}

void TickEditor::refreshLabels() {
    if (!m_mainLayer) return;

    auto label = [&](const char* id, const char* text, CCPoint pos, float scale = 0.4f) {
        auto* old = m_mainLayer->getChildByID(id);
        if (old) old->removeFromParentAndCleanup(true);

        auto* lbl = CCLabelBMFont::create(text, "bigFont.fnt");
        if (!lbl) return;
        lbl->setID(id);
        lbl->setScale(scale);
        lbl->setPosition(pos);
        m_mainLayer->addChild(lbl);
    };

    const auto center = m_mainLayer->getContentSize() / 2;
    char buf[256];

    std::snprintf(buf, sizeof(buf), "tick %llu  (cbf %u/%u)",
                  static_cast<unsigned long long>(cursor_),
                  subStepIndex_, report_.cbfSubdivisions);
    label("cursor-label", buf, center + CCPoint(0.0f, 78.0f));

    // Find the window that covers the cursor.
    const sim::InputWindowResult* active = nullptr;
    for (const auto& in : report_.inputs) {
        if (static_cast<int64_t>(cursor_) >= in.earliestValidStep &&
            static_cast<int64_t>(cursor_) <= in.latestValidStep) {
            active = &in;
            break;
        }
    }

    if (active) {
        std::snprintf(buf, sizeof(buf), "input #%zu  window [%lld, %lld]  width %d",
                      active->eventIndex,
                      static_cast<long long>(active->earliestValidStep),
                      static_cast<long long>(active->latestValidStep),
                      active->frameWindowWidth);
        label("window-label", buf, center + CCPoint(0.0f, 58.0f));

        std::snprintf(buf, sizeof(buf), "CBF width %.4f ticks (%.3f visual frames)",
                      active->cbfWidthTicks, active->cbfWidthVisualFrames);
        label("cbf-label", buf, center + CCPoint(0.0f, 38.0f));

        std::snprintf(buf, sizeof(buf), "difficulty: %s",
                      sim::difficultyName(active->difficulty));
        label("diff-label", buf, center + CCPoint(0.0f, 18.0f));
    } else {
        label("window-label", "no input window covers this tick",
              center + CCPoint(0.0f, 58.0f));
    }

    std::snprintf(buf, sizeof(buf), "macro: %zu events | completed: %s",
                  macro_.events.size(), report_.macroCompleted ? "yes" : "no");
    label("macro-label", buf, center + CCPoint(0.0f, -50.0f), 0.35f);

}

} // namespace fwa
