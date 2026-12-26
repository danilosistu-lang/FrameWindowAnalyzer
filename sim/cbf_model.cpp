#include "sim/cbf_model.hpp"

#include <algorithm>
#include <cmath>

namespace sim {

std::vector<uint8_t> buildTickButtons(const MacroSequence& macro, uint64_t ticks) {
    // Delegate to the O(n) implementation on MacroSequence.
    (void)ticks;
    return macro.toTickButtons(0);
}

void stepTickSubstep(Game& g, uint8_t prevButtons, uint8_t nextButtons, double alpha) {
    if (alpha <= 0.0) { stepTick(g, nextButtons); return; }
    if (alpha >= 1.0) { stepTick(g, prevButtons); return; }

    // Pre-edge: integrate with the old state for alpha * dt. The step delta is
    // kPhysicsStepDt * stepScale, so sub-steps work at any TPS (a 6000 TPS
    // split step advances 1/6000 s total, not 0.25 s).
    const double stepDt = kPhysicsStepDt * g.stepScale * g.effects.timeWarp;
    const double dtPre = stepDt * alpha;
    const double dtPost = stepDt * (1.0 - alpha);

    // Pre-integration only moves the players; trigger pre-work is still run.
    if (!g.dead) {
        g.p1.stepPhysics(dtPre, g.p1.s.onGround);
        if (g.dualActive && g.p2.s.alive) {
            g.p2.stepPhysics(dtPre, g.p2.s.onGround);
        }
        stepMoveCommands(g, dtPre);
    }

    // Exact edge transition at alpha: the new buttons take effect now.
    const uint8_t changed = static_cast<uint8_t>(prevButtons ^ nextButtons);
    const bool p1Pressed  = (changed & 1u) && (nextButtons & 1u);
    const bool p1Released = (changed & 1u) && !(nextButtons & 1u);
    const bool p2Pressed  = (changed & 2u) && (nextButtons & 2u);
    const bool p2Released = (changed & 2u) && !(nextButtons & 2u);

    if (!g.dead && g.p1.s.alive) {
        if (p1Pressed)  g.p1.onPress();
        if (p1Released) g.p1.onRelease();
        g.p1.s.holding = (nextButtons & 1u) != 0;
    }
    if (g.dualActive && !g.dead && g.p2.s.alive) {
        if (p2Pressed)  g.p2.onPress();
        if (p2Released) g.p2.onRelease();
        g.p2.s.holding = (nextButtons & 2u) != 0;
    }

    // Post-edge: integrate with the new state, then collide.
    if (!g.dead) {
        g.p1.stepPhysics(dtPost, g.p1.s.onGround);
        checkPointActivations(g, g.p1, p1Pressed);
        CollideResult cr = collidePlayer(g, g.p1);
        if (cr.died) {
            g.dead = true;
            g.deathTick = g.tick;
            g.p1.s.alive = false;
        } else {
            updateRotation(g.p1, dtPost);
        }

        if (g.dualActive && g.p2.s.alive && !g.dead) {
            g.p2.stepPhysics(dtPost, g.p2.s.onGround);
            checkPointActivations(g, g.p2, p2Pressed);
            CollideResult cr2 = collidePlayer(g, g.p2);
            if (cr2.died) {
                g.dead = true;
                g.deathTick = g.tick;
                g.p2.s.alive = false;
            } else {
                updateRotation(g.p2, dtPost);
            }
        }

        stepMoveCommands(g, dtPost);
        updateCamera(g, dtPost);

        const double endX = g.world->header.levelLength - 300.0 / g.cameraZoom;
        if (g.endTriggerFired || g.p1.s.x >= endX) g.completed = true;
    }

    g.prevButtons = nextButtons;
    ++g.tick;
}

void recordSample(ReplayResult& rr, const Game& g, const ReplayOptions& opts) {
    if (!opts.recordTrajectory) return;
    TrajectorySample s;
    s.tick = g.tick;
    s.x = g.p1.s.x;
    s.y = g.p1.s.y;
    s.vy = g.p1.s.vy;
    s.mode = g.p1.s.mode;
    s.onGround = g.p1.s.onGround;
    s.alive = g.p1.s.alive;
    rr.trajectory.push_back(s);
}

double ReplayOptions::effectiveTps(const MacroSequence& macro) const noexcept {
    switch (tpsMode) {
        case ReplayTpsMode::Force240: return sim::tps::kNativeTps;
        case ReplayTpsMode::ForceTps: return sim::tps::clampTps(replayTps);
        case ReplayTpsMode::MacroNative:
        default:                      return sim::tps::clampTps(macro.macroTps);
    }
}

ReplayResult replayMacro(const World& w, const MacroSequence& macro,
                         const ReplayOptions& opts, uint64_t maxTicks) {
    ReplayResult rr;
    Game g;
    g.reset(w);

    // Run the macro at its own rate: one physics step per macro step, with the
    // per-step delta scaled so 1/tps seconds of game time elapse each step.
    // At tps == 240 this is exactly the stock loop (stepScale == 1.0).
    const double tps = opts.effectiveTps(macro);
    g.stepScale = sim::tps::stepScaleFor(tps);
    const uint64_t hardLimit = maxTicks ? maxTicks : 240ull * 60ull * 30ull;
    const std::vector<uint8_t> buttons = buildTickButtons(macro, 0);

    g.prevButtons = 0;
    if (opts.recordSnapshots) {
        GameSnapshot s0;
        s0.tick = 0;
        s0.game = g;
        rr.snapshots.push_back(std::move(s0));
    }

    for (uint64_t t = 0; t < hardLimit; ++t) {
        const uint8_t btn = t < buttons.size() ? buttons[t] : (buttons.empty() ? 0u : buttons.back());
        const bool ok = stepTick(g, btn);
        recordSample(rr, g, opts);
        if (opts.recordSnapshots && opts.snapshotInterval > 0 &&
            (g.tick % opts.snapshotInterval) == 0) {
            GameSnapshot s;
            s.tick = g.tick;
            s.game = g;
            rr.snapshots.push_back(std::move(s));
        }
        if (!ok) { rr.died = true; rr.deathTick = g.deathTick; break; }
        if (g.completed) { rr.completed = true; break; }
    }

    rr.finalTick = g.tick;
    rr.finalX = g.p1.s.x;
    rr.finalY = g.p1.s.y;
    return rr;
}

ReplayResult replayMacroWithCbf(const World& w, const MacroSequence& macro,
                                const ReplayOptions& opts, uint64_t maxTicks) {
    ReplayResult rr;
    Game g;
    g.reset(w);

    const double tps = opts.effectiveTps(macro);
    g.stepScale = sim::tps::stepScaleFor(tps);
    const uint64_t hardLimit = maxTicks ? maxTicks : 240ull * 60ull * 30ull;

    // Bucket events by tick. Include an explicit timeline end even when there
    // are no events, so an all-no-input macro retains its full duration.
    const uint64_t maxStep = macro.spanTicks();
    std::vector<std::vector<const MacroEvent*>> byTick(maxStep + 2);
    for (const MacroEvent& e : macro.events) {
        if (e.step + 1 < byTick.size()) byTick[e.step].push_back(&e);
    }

    uint8_t prevButtons = 0;

    for (uint64_t t = 0; t < hardLimit; ++t) {
        const std::vector<const MacroEvent*>* evs =
            t < byTick.size() ? &byTick[t] : nullptr;

        // Compute the final state for this tick.
        uint8_t nextButtons = prevButtons;
        if (evs) {
            for (const MacroEvent* e : *evs) {
                if (e->player2) {
                    nextButtons = e->down ? static_cast<uint8_t>(nextButtons | 2u)
                                          : static_cast<uint8_t>(nextButtons & ~2u);
                } else {
                    nextButtons = e->down ? static_cast<uint8_t>(nextButtons | 1u)
                                          : static_cast<uint8_t>(nextButtons & ~1u);
                }
            }
        }

        // Find the mid-tick edge alpha (first event with a sub-step offset).
        double alpha = -1.0;
        if (evs) {
            for (const MacroEvent* e : *evs) {
                if (e->subStepOffset > 1e-9) {
                    alpha = e->subStepOffset;
                    break;
                }
            }
        }

        if (alpha > 0.0 && alpha < 1.0) {
            // Split: old state pre-edge, new state post-edge.
            uint8_t midButtons = prevButtons;
            for (const MacroEvent* e : *evs) {
                if (e->subStepOffset >= alpha - 1e-9) continue;
                if (e->player2) {
                    midButtons = e->down ? static_cast<uint8_t>(midButtons | 2u)
                                         : static_cast<uint8_t>(midButtons & ~2u);
                } else {
                    midButtons = e->down ? static_cast<uint8_t>(midButtons | 1u)
                                         : static_cast<uint8_t>(midButtons & ~2u);
                }
            }
            stepTickSubstep(g, midButtons, nextButtons, alpha);
        } else {
            stepTick(g, nextButtons);
        }

        recordSample(rr, g, opts);
        if (opts.recordSnapshots && opts.snapshotInterval > 0 &&
            (g.tick % opts.snapshotInterval) == 0) {
            GameSnapshot s;
            s.tick = g.tick;
            s.game = g;
            rr.snapshots.push_back(std::move(s));
        }

        prevButtons = nextButtons;

        if (g.dead) { rr.died = true; rr.deathTick = g.deathTick; break; }
        if (g.completed) { rr.completed = true; break; }
    }

    rr.finalTick = g.tick;
    rr.finalX = g.p1.s.x;
    rr.finalY = g.p1.s.y;
    return rr;
}

const GameSnapshot* findSnapshot(const std::vector<GameSnapshot>& snaps, uint64_t tick) {
    if (snaps.empty()) return nullptr;
    size_t lo = 0, hi = snaps.size();
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (snaps[mid].tick <= tick) lo = mid + 1;
        else hi = mid;
    }
    if (lo == 0) return nullptr;
    return &snaps[lo - 1];
}

} // namespace sim
