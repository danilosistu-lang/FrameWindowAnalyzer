#include "sim/search.hpp"
#include "sim/search_internal.hpp"
#include "sim/tps.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

namespace sim {

using namespace search_internal;

namespace {

bool approxEqual(double a, double b) noexcept {
    return std::abs(a - b) <= 1e-6 * std::max(1.0, std::abs(a) + std::abs(b));
}

// ---------------------------------------------------------------------------
// Core beam-search loop on a single Game state chain. The engine alternates
// between an expanding beam and periodic consolidation into full snapshots so
// the search never grows Game copies without bound.
// ---------------------------------------------------------------------------
SearchResult runSearch(const World& world, const MacroSequence* prefix,
                       uint64_t startTick, const SearchOptions& opts) {
    using clock = std::chrono::steady_clock;
    const auto t0 = clock::now();

    SearchResult res;

    // Reject degenerate worlds up front. A world with no gameplay objects,
    // or whose end line (levelLength - 300, cameraZoom starts at 1.0 --
    // see step.cpp) is at/behind the start, is "completed" by the very
    // first stepTick() with action 0. That was the F2 symptom: the
    // level-string halves were swapped, the header was parsed as a single
    // decoration at (15,15), and levelLength became 315. Fail fast instead
    // of faking a solve. A valid world may instead complete after many
    // no-input steps; planToMacro() preserves that timeline explicitly.
    bool hasGameplayObject = false;
    for (const sim::ObjectDef& o : world.objects) {
        if (o.kind != sim::ObjectKind::Decoration) { hasGameplayObject = true; break; }
    }
    if (!hasGameplayObject) {
        res.message = "world has no gameplay objects";
        return res;
    }
    if (world.header.levelLength - 300.0 <= world.header.startX) {
        res.message = "level end is at or behind the start position";
        return res;
    }

    Context ctx;
    ctx.world = &world;
    ctx.opts = &opts;

    if (opts.inferItemGoals) inferItemGoals(ctx);

    Game start;
    start.reset(world);
    // Run the whole search at the requested rate: every step advances
    // 1/targetTps seconds, so a 6000 TPS search explores 25x finer input
    // granularity while covering the same real-time level.
    start.stepScale = sim::tps::stepScaleFor(opts.targetTps);
    const uint32_t minHold = opts.minHoldTicks();

    if (prefix) {
        // The prefix macro is rescaled onto the search rate before replaying so
        // its real-time behaviour matches the continuation being searched.
        sim::MacroSequence scaled = *prefix;
        if (!approxEqual(scaled.macroTps, opts.targetTps)) {
            scaled.rescaleToTps(opts.targetTps);
        }
        const uint64_t prefixEnd = static_cast<uint64_t>(
            std::max(0.0, std::round(static_cast<double>(startTick))));
        const std::vector<uint8_t> buttons = scaled.toTickButtons(prefixEnd + 2);
        for (uint64_t t = 0; t < prefixEnd && !start.dead && !start.completed; ++t) {
            const uint8_t b = t < buttons.size() ? buttons[t] : 0u;
            stepTick(start, b);
        }
        if (start.dead) {
            res.message = "prefix macro dies before the repair point";
            return res;
        }
    }

    BeamNode root;
    root.game = start;
    root.chain = nullptr;
    root.action = 0;
    root.score = 0.0f;
    root.depth = static_cast<uint32_t>(startTick);
    root.holdRun = minHold;   // root may make any first move
    root.lastChangeRun = 0;
    ctx.beam.push_back(std::move(root));

    const uint32_t beamWidth = opts.beamWidth ? opts.beamWidth : 150;

    // The budget is authored in real time (maxTicks at 240 Hz => N/240 s).
    // Convert it to steps at the search rate so a 6000 TPS run is not cut short
    // after 1/25th of the level.
    const double tickScale = sim::tps::clampTps(opts.targetTps) / sim::tps::kNativeTps;
    const uint64_t stepBudget = static_cast<uint64_t>(
        std::max(1.0, std::round(static_cast<double>(opts.maxTicks) * tickScale)));

    uint64_t ticks = startTick;
    uint32_t layers = 0;
    uint32_t restarts = 0;

    // Group expansion: each layer expands every beam node by one tick with the
    // candidate button actions {0, 1, 2, 3}, then prunes to the beam width.
    while (!ctx.beam.empty() && ticks < startTick + stepBudget) {
        if (opts.onLayer) {
            opts.onLayer(layers, ctx.beam.size(),
                         static_cast<double>(ticks - startTick) /
                         static_cast<double>(std::max<uint32_t>(1, opts.maxTicks)));
        }

        std::vector<BeamNode> children;
        children.reserve(ctx.beam.size() * 4);

        for (const BeamNode& node : ctx.beam) {
            for (uint8_t action = 0; action < 4; ++action) {
                // Minimum-hold guard: an action change is rejected while the
                // current run is shorter than the minimum hold. Without it a
                // 6000 TPS search spends its beam on press/release flutter
                // 1/6000 s apart that no real bot can execute. Because a
                // change resets the run, the guard only ever blocks *rapid*
                // toggling — never the change itself.
                if (action != node.action && node.holdRun < minHold) continue;

                BeamNode child = node;
                child.action = action;
                child.depth = node.depth + 1;
                if (action == node.action) {
                    child.holdRun = node.holdRun + 1;
                    child.lastChangeRun = node.lastChangeRun;
                } else {
                    child.lastChangeRun = node.holdRun;
                    child.holdRun = 1;
                }
                child.chain = std::make_shared<const ActionChain>(
                    ActionChain{action, node.chain ? node.chain->length + 1 : 1, node.chain});

                const bool alive = stepTick(child.game, action);
                if (!alive) {
                    recordKillZone(ctx, child.game, opts.killZoneRadius);
                    continue;
                }

                child.score = scoreNode(ctx, child.game, child.depth);
                // Press/release churn is punished proportionally to the rate:
                // at 240 Hz a toggle costs `pressCost`, at 6000 Hz it costs 25x
                // so the real-time cost of twitchy plans stays constant.
                if (action != node.action) {
                    child.score -= static_cast<float>(opts.scaledPressCost());
                }
                // Dedup before moving: tryInsertSeen inspects the child
                // state, which a push_back(move) would leave unspecified.
                if (!tryInsertSeen(ctx, child.game)) {
                    continue;
                }

                children.push_back(std::move(child));

                if (children.back().game.completed) {
                    // Success: walk the persistent chain back to the root.
                    std::vector<uint8_t> plan;
                    for (auto link = children.back().chain; link; link = link->prev) {
                        plan.push_back(link->action);
                    }
                    std::reverse(plan.begin(), plan.end());

                    res.ok = true;
                    res.message = "level completed";
                    res.macro = planToMacro(ctx, plan, startTick);
                    res.ticksSearched = ticks - startTick;
                    res.layersExpanded = layers + 1;
                    res.restarts = restarts;
                    res.elapsedMs = std::chrono::duration<double, std::milli>(
                        clock::now() - t0).count();
                    return res;
                }
            }
        }

        if (children.empty()) {
            res.message = "beam exhausted (all children died)";
            break;
        }

        pruneBeam(ctx, children, beamWidth);
        ctx.beam = std::move(children);

        // Failure learning: restart widening when the beam collapses.
        if (ctx.beam.size() == 1 && opts.enableBackoff && restarts < opts.maxRestarts) {
            if (shouldRestart(ctx, static_cast<uint32_t>(ticks))) {
                ++restarts;
                clearSeen(ctx);
            }
        }

        detectPortalDebt(ctx, ctx.beam.front().game);

        ++ticks;
        ++layers;
    }

    if (!res.ok) {
        res.message = ctx.beam.empty()
            ? "no surviving states"
            : "tick budget exhausted before completion";
    }

    res.ticksSearched = ticks - startTick;
    res.layersExpanded = layers;
    res.restarts = restarts;
    res.elapsedMs = std::chrono::duration<double, std::milli>(clock::now() - t0).count();
    return res;
}

} // namespace

SearchResult searchPath(const World& world, const SearchOptions& opts) {
    return runSearch(world, nullptr, 0, opts);
}

SearchResult repairMacro(const World& world, const MacroSequence& broken,
                         uint64_t fromTick, const SearchOptions& opts) {
    SearchResult res = runSearch(world, &broken, fromTick, opts);
    res.repaired = res.ok;
    res.repairFromTick = fromTick;
    if (res.ok) {
        // Merge: keep the broken prefix, splice the continuation events.
        MacroSequence merged = broken;
        for (const MacroEvent& e : res.macro.events) {
            if (e.step + 1 <= fromTick) continue;
            merged.events.push_back(e);
        }
        // The continuation owns the repaired timeline end; do not retain a
        // stale end from the broken prefix.
        merged.endStep = res.macro.endStep;
        merged.sourceFormat = MacroFormat::Unknown;
        std::sort(merged.events.begin(), merged.events.end(),
                  [](const MacroEvent& a, const MacroEvent& b) {
                      return a.step < b.step || (a.step == b.step && a.subStepOffset < b.subStepOffset);
                  });
        res.macro = std::move(merged);
    }
    return res;
}

bool liveCopilotStep(const World& world, Game& g, const SearchOptions& opts,
                     uint8_t& outButtons) {
    // One-step lookahead: pick the action with the best immediate survival score.
    float bestScore = -1e30f;
    bool found = false;

    for (uint8_t action = 0; action < 4; ++action) {
        Game trial = g;
        if (!stepTick(trial, action)) continue;

        Context tmp;
        tmp.world = &world;
        tmp.opts = &opts;
        const float score = scoreNode(tmp, trial, static_cast<uint32_t>(g.tick));
        if (score > bestScore) {
            bestScore = score;
            outButtons = action;
            found = true;
        }
    }
    return found;
}

} // namespace sim
