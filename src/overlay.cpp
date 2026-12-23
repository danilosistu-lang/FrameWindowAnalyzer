#include "overlay.hpp"
#include "settings.hpp"
#include "simplanner.hpp"
#include "sim/gdmath.hpp"

#include <cmath>
#include <cstdio>

namespace fwa {

using namespace cocos2d;

Overlay* Overlay::create() {
    auto* node = new Overlay();
    if (node && node->init()) {
        node->autorelease();
        return node;
    }
    delete node;
    return nullptr;
}

bool Overlay::init() {
    if (!CCNode::init()) return false;

    worldNode_ = CCDrawNode::create();
    if (worldNode_) addChild(worldNode_);

    hudNode_ = CCNode::create();
    if (hudNode_) addChild(hudNode_);

    this->scheduleUpdate();
    return true;
}

ccColor4F Overlay::colorForDifficulty(sim::WindowDifficulty d) const {
    switch (d) {
        case sim::WindowDifficulty::CbfOnlySubFp:   return {1.0f, 0.2f, 1.0f, 1.0f}; // magenta
        case sim::WindowDifficulty::SubFpCbf:       return {1.0f, 0.2f, 1.0f, 1.0f};
        case sim::WindowDifficulty::FramePerfect1f: return {1.0f, 0.6f, 0.1f, 1.0f}; // orange
        case sim::WindowDifficulty::Tight2to3f:     return {1.0f, 0.9f, 0.2f, 1.0f}; // yellow
        default:                                    return {0.2f, 1.0f, 0.4f, 1.0f}; // green
    }
}

void Overlay::attachToLayer(GJBaseGameLayer* layer) {
    layer_ = layer;
    if (layer_ && layer_->m_objectLayer && getParent() != layer_->m_objectLayer) {
        removeFromParentAndCleanup(false);
        layer_->m_objectLayer->addChild(this, 100);
    }
    rebuildWorldSpace();
    rebuildHud();
}

void Overlay::detachFromLayer() {
    removeFromParentAndCleanup(false);
    layer_ = nullptr;
}

void Overlay::setReport(const sim::WindowCountReport* report) {
    if (!report) {
        report_ = nullptr;
        pairCursor_ = 0;
        rebuildWorldSpace();
        rebuildHud();
        return;
    }
    // Copy: the caller's report lives in SimPlanner's unique_ptr and is
    // freed on the next publish.
    ownedReport_.push_back(*report);
    report_ = &ownedReport_.back();
    pairCursor_ = 0;
    rebuildWorldSpace();
    rebuildHud();
}

void Overlay::setNanPrecision(const sim::NanPrecisionResult* result) {
    if (!result) {
        nan_ = nullptr;
        rebuildHud();
        return;
    }
    ownedNan_.push_back(*result);
    nan_ = &ownedNan_.back();
    rebuildHud();
}

void Overlay::setVisibleLayers(bool trajectory, bool brackets, bool pairs, bool hud) {
    showTrajectory_ = trajectory;
    showBrackets_ = brackets;
    showPairs_ = pairs;
    showHud_ = hud;
    rebuildWorldSpace();
    rebuildHud();
}

void Overlay::nextPair() {
    if (!report_ || report_->pairs.empty()) return;
    pairCursor_ = (pairCursor_ + 1) % report_->pairs.size();
    rebuildHud();
}

void Overlay::prevPair() {
    if (!report_ || report_->pairs.empty()) return;
    pairCursor_ = (pairCursor_ + report_->pairs.size() - 1) % report_->pairs.size();
    rebuildHud();
}

void Overlay::toggleHud() {
    showHud_ = !showHud_;
    if (hudNode_) hudNode_->setVisible(showHud_);
}

void Overlay::rebuildWorldSpace() {
    if (!worldNode_) return;
    worldNode_->clear();

    if (!report_) return;

    // Trajectory ribbon: one segment per input, coloured by difficulty.
    if (showTrajectory_) {
        ccColor4F prevColor{0.3f, 0.8f, 1.0f, 0.8f};
        for (size_t i = 0; i < report_->inputs.size(); ++i) {
            const auto& in = report_->inputs[i];
            const ccColor4F c = colorForDifficulty(in.difficulty);

            // Draw a small diamond marker at the click location.
            const CCPoint p(in.playerX, in.playerY);
            worldNode_->drawDot(p, 4.0f, c);

            if (i > 0) {
                const auto& prev = report_->inputs[i - 1];
                worldNode_->drawSegment(CCPoint(prev.playerX, prev.playerY), p,
                                        2.0f, prevColor);
            }
            prevColor = c;
        }
    }

    // Window brackets + CBF inner bars at each click.
    if (showBrackets_) {
        for (const auto& in : report_->inputs) {
            // Units travelled per stock tick at 1x speed (Player::speedUnitsPerTick).
            const float tickLen = static_cast<float>(
                sim::kSpeedNormal * sim::kBaseSpeedMult *
                (sim::kPhysicsStepDt / sim::kTimeWarpDefault));
            const float x0 = in.playerX + static_cast<float>(in.earliestValidStep - static_cast<int64_t>(in.nominalStep)) * tickLen;
            const float x1 = in.playerX + static_cast<float>(in.latestValidStep - static_cast<int64_t>(in.nominalStep)) * tickLen;
            const ccColor4F c = colorForDifficulty(in.difficulty);

            // Outer bracket: survival window.
            worldNode_->drawSegment(CCPoint(x0, in.playerY), CCPoint(x1, in.playerY), 3.0f, c);

            // Inner bar: CBF sub-step window shown at a sub-tick scale.
            const float cbfW = static_cast<float>(in.cbfWidthTicks) * tickLen;
            if (cbfW > 0.01f) {
                const float cx = in.playerX;
                worldNode_->drawSegment(CCPoint(cx - cbfW * 0.5f, in.playerY + 6.0f),
                                        CCPoint(cx + cbfW * 0.5f, in.playerY + 6.0f),
                                        2.0f, ccColor4F{1.0f, 0.2f, 1.0f, 1.0f});
            }

            // Optimal centre diamond.
            worldNode_->drawDot(CCPoint(in.playerX, in.playerY - 6.0f), 3.0f,
                                ccColor4F{1.0f, 1.0f, 1.0f, 1.0f});
        }
    }

    // Dependent pair arcs.
    if (showPairs_ && !report_->pairs.empty()) {
        for (const auto& p : report_->pairs) {
            const CCPoint a(p.posAx, p.posAy);
            const CCPoint b(p.posBx, p.posBy);

            // Quadratic bezier arc sampled in 8 segments.
            CCPoint prev = a;
            for (int s = 1; s <= 8; ++s) {
                const float t = static_cast<float>(s) / 8.0f;
                const CCPoint mid((a.x + b.x) * 0.5f, std::max(a.y, b.y) + 40.0f);
                const float mt = 1.0f - t;
                const CCPoint pt(mt * mt * a.x + 2 * mt * t * mid.x + t * t * b.x,
                                 mt * mt * a.y + 2 * mt * t * mid.y + t * t * b.y);
                worldNode_->drawSegment(prev, pt, 1.5f,
                                        p.isStrictlyDependent ? ccColor4F{1.0f, 0.3f, 0.5f, 0.9f}
                                                             : ccColor4F{0.5f, 0.5f, 1.0f, 0.6f});
                prev = pt;
            }
        }
    }
}

void Overlay::rebuildHud() {
    if (!hudNode_) return;
    hudNode_->removeAllChildren();
    if (!report_) return;

    const auto winSize = CCDirector::get()->getWinSize();

    const float cardW = 260.0f;
    const float cardH = nan_ ? 208.0f : 148.0f;
    float x = winSize.width - cardW - 8.0f;
    float y = winSize.height - cardH - 8.0f;

    // x/y start at TopRight; only the axes that actually move are reassigned.
    switch (Settings::get().overlayCorner()) {
        case OverlayCorner::TopLeft:     x = 8.0f; break;
        case OverlayCorner::BottomLeft:  x = 8.0f; y = 8.0f; break;
        case OverlayCorner::BottomRight: y = 8.0f; break;
        default: break;
    }

    // Card background drawn with a plain draw node (no extension dependency).
    if (auto* bg = cocos2d::CCDrawNode::create()) {
        const CCPoint bl(x, y);
        const CCPoint br(x + cardW, y);
        const CCPoint tr(x + cardW, y + cardH);
        const CCPoint tl(x, y + cardH);
        bg->drawPolygon(const_cast<CCPoint*>(&bl), 4, ccColor4F{0.06f, 0.07f, 0.12f, 0.86f},
                        1.0f, ccColor4F{0.35f, 0.55f, 0.9f, 0.9f});
        (void)br; (void)tr; (void)tl;
        hudNode_->addChild(bg);
    }

    char line[256];
    float cursor = y + cardH - 16.0f;

    auto label = [&](const char* text, ccColor3B colour = ccc3(255, 255, 255)) {
        auto* lbl = CCLabelBMFont::create(text, "bigFont.fnt");
        if (!lbl) return;
        lbl->setScale(0.32f);
        lbl->setAnchorPoint(CCPoint(0.0f, 0.5f));
        lbl->setPosition(CCPoint(x + 8.0f, cursor));
        lbl->setColor(colour);
        hudNode_->addChild(lbl);
        cursor -= 13.0f;
    };

    std::snprintf(line, sizeof(line), "FWA | %s", sim::macroFormatName(report_->sourceFormat));
    label(line, ccc3(120, 200, 255));

    std::snprintf(line, sizeof(line), "CBF-only: %u  1f: %u  2-3f: %u  lenient: %u",
                  report_->cbfOnlyCount, report_->framePerfect1fCount,
                  report_->tight2to3fCount, report_->lenientCount);
    label(line);

    std::snprintf(line, sizeof(line), "tightest: #%zu  %.4f ticks",
                  report_->tightestInputIndex, report_->minCbfWidthTicks);
    label(line, ccc3(255, 140, 220));

    std::snprintf(line, sizeof(line), "pairs: %zu  (%s)",
                  report_->pairs.size(),
                  report_->usedVulkanTurbo ? report_->computeDeviceName.c_str() : "CPU");
    label(line);

    if (nan_) {
        // Preset + probabilistic completion model.
        std::snprintf(line, sizeof(line), "preset: %s", report_->presetName.c_str());
        label(line, ccc3(160, 255, 160));

        std::snprintf(line, sizeof(line), "raw: %.2f sigma/s   nerve: %.2f sigma/s",
                      nan_->rawPrecisionSigmaPerSec, nan_->nerveInflatedSigmaPerSec);
        label(line, ccc3(255, 220, 120));

        std::snprintf(line, sizeof(line), "P(clear): %.3g   E[T]: %.3g s",
                      nan_->pClear, nan_->expectedCompletionSec);
        label(line);

        // 12-tier tally, compact: "0-1:3 1-2:2 2-3:1 ..." on two lines.
        auto tierLine = [&](uint32_t from, uint32_t to) {
            std::string t;
            for (uint32_t i = from; i < to; ++i) {
                t += sim::nanTier(i).sidebarLabel;
                t += ":";
                t += std::to_string(nan_->tiers[i].inputs);
                t += " ";
            }
            label(t.c_str(), ccc3(200, 200, 255));
        };
        tierLine(0, 6);
        tierLine(6, sim::kNanTierCount);
    }

    std::snprintf(line, sizeof(line), "counted in %.1f ms", report_->elapsedMs);
    label(line, ccc3(160, 160, 160));

    // Interactive 2D heatmap of the selected dependent pair.
    if (showPairs_ && !report_->pairs.empty()) {
        const sim::DependentPairInfo& p = report_->pairs[pairCursor_ % report_->pairs.size()];

        const float hmW = std::min(104.0f, 8.0f * static_cast<float>(p.gridWidth));
        const float hmH = std::min(52.0f, 8.0f * static_cast<float>(p.gridHeight));
        const CCPoint origin(x + 8.0f, y + 8.0f);

        auto* grid = CCDrawNode::create();
        if (grid) {
            const float cw = hmW / static_cast<float>(p.gridWidth);
            const float ch = hmH / static_cast<float>(p.gridHeight);
            for (uint32_t row = 0; row < p.gridHeight; ++row) {
                for (uint32_t col = 0; col < p.gridWidth; ++col) {
                    const bool valid = p.validityGrid[row * p.gridWidth + col] != 0;
                    const ccColor4F c = valid ? ccColor4F{0.2f, 0.9f, 0.4f, 0.85f}
                                              : ccColor4F{0.85f, 0.15f, 0.2f, 0.85f};
                    grid->drawDot(origin + CCPoint((col + 0.5f) * cw, (row + 0.5f) * ch),
                                  std::min(cw, ch) * 0.45f, c);
                }
            }
            grid->setPosition(CCPoint(0, 0));
            hudNode_->addChild(grid);

            std::snprintf(line, sizeof(line), "pair %zu/%zu opt(%d,%d)",
                          pairCursor_ + 1, report_->pairs.size(),
                          p.optimalDeltaA, p.optimalDeltaB);
            auto* pl = CCLabelBMFont::create(line, "bigFont.fnt");
            if (pl) {
                pl->setScale(0.22f);
                pl->setAnchorPoint(CCPoint(0.0f, 0.5f));
                pl->setPosition(origin + CCPoint(hmW + 6.0f, 4.0f));
                hudNode_->addChild(pl);
            }
        }
    }

    hudNode_->setVisible(showHud_);
}

void Overlay::update(float dt) {
    hudRefreshTimer_ += dt;

    // Pull the newest report from the planner when counting finishes.
    if (!report_) {
        if (const sim::WindowCountReport* r = SimPlanner::get().lastReport()) {
            setReport(r);
        }
    }

    if (hudRefreshTimer_ > 0.5f) {
        hudRefreshTimer_ = 0.0f;
        if (showHud_) rebuildHud();
    }
}

} // namespace fwa
