// ===========================================================================
// main.cpp — Geode entry point, $modify hooks, hotkeys, Safe Mode isolation.
//
// Hooks:
//   PlayLayer::setupHasCompleted / resetLevel / destroyPlayer / levelComplete
//   GJBaseGameLayer::update / processCommands / processQueuedButtons
//   GJEffectManager (counter changes)
//   CCKeyboardDispatcher (F1-F8 hotkeys)
// ===========================================================================

#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GJEffectManager.hpp>
#include <Geode/modify/CCKeyboardDispatcher.hpp>
#include <Geode/ui/Notification.hpp>

#include "engine.hpp"
#include "overlay.hpp"
#include "editor.hpp"
#include "simplanner.hpp"
#include "sim/tps.hpp"
#include "sim/macro_parsers.hpp"
#include <cmath>
#include <string_view>
#include "settings.hpp"
#include "ui/menu.hpp"
#include "ui/tps_page.hpp"
#include "hitborder_view.hpp"
#include "fwa/version.hpp"

using namespace geode::prelude;
using namespace fwa;

namespace {

Overlay* g_overlay = nullptr;

void ensureOverlay(PlayLayer* layer) {
    if (!g_overlay) {
        g_overlay = Overlay::create();
    }
    if (g_overlay && layer) {
        g_overlay->attachToLayer(layer);
    }
}

} // namespace

// ===========================================================================
// PlayLayer hooks
// ===========================================================================
class $modify(FWAPlayLayer, PlayLayer) {
    static void onModify(auto& self) {
        // Run after other gameplay mods so our mirror sees final state.
        if (auto res = self.getHook("PlayLayer::update"); res) {
            // ordering hint only; no-op when absent
        }
    }

    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) return false;

        Engine::get().attach(this);
        ensureOverlay(this);

        if (g_overlay && Settings::get().showOverlayAfterCount()) {
            // Overlay auto-activates when counting finishes.
        }
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        Engine::get().onLevelReset();
        if (g_overlay) g_overlay->setReport(nullptr);
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        Engine::get().onPlayerDeath();
        PlayLayer::destroyPlayer(player, object);
    }

    void levelComplete() {
        Engine::get().onLevelComplete();
        PlayLayer::levelComplete();
    }

    void onQuit() {
        Engine::get().detach();
        if (g_overlay) {
            g_overlay->detachFromLayer();
            g_overlay->release();
            g_overlay = nullptr;
        }
        PlayLayer::onQuit();
    }
};

// ===========================================================================
// GJBaseGameLayer hooks
// ===========================================================================
class $modify(FWABaseGameLayer, GJBaseGameLayer) {
    // Capture the true held-button state through the native button router.
    void handleButton(bool down, int button, bool isPlayer1) {
        Engine::get().onButton(down, button, isPlayer1);
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void update(float dt) {
        GJBaseGameLayer::update(dt);

        // After the real tick, feed the mirror / macro player with the held
        // state observed during this tick.
        Engine::get().onGameTick(Engine::get().heldButtons());
    }
};

// ===========================================================================
// Keyboard hotkeys (F1-F8)
// ===========================================================================
class $modify(FWAKeyboard, CCKeyboardDispatcher) {
    bool dispatchKeyboardMSG(enumKeyCodes key, bool down, bool repeat, double timestamp) {
        if (!repeat && down) {
            switch (key) {
                case KEY_F1: {
                    if (auto* menu = MainMenu::create()) menu->show();
                    return true;
                }
                case KEY_F2:
                    if (Engine::get().startLivePathfinder()) {
                        Notification::create("FWA: live pathfinder started", NotificationIcon::Info)->show();
                    } else {
                        Notification::create("FWA: no level loaded to search", NotificationIcon::Error)->show();
                    }
                    return true;
                case KEY_F3: {
                    const auto* rep = SimPlanner::get().lastReport();
                    if (!rep) {
                        Notification::create("FWA: no count report yet", NotificationIcon::Error)->show();
                        return true;
                    }
                    if (auto* editor = TickEditor::create()) {
                        editor->setContext(sim::MacroSequence{}, *rep);
                        editor->show();
                    }
                    return true;
                }
                case KEY_F4:
                    if (!Engine::get().attached()) {
                        Notification::create("FWA: no level loaded to solve", NotificationIcon::Error)->show();
                        return true;
                    }
                    SimPlanner::get().startSolve(Engine::get().world(),
                                                 Settings::get().searchTps());
                    Notification::create("FWA: solving level at " +
                                             std::to_string(static_cast<int>(
                                                 Settings::get().searchTps())) + " TPS...",
                                         NotificationIcon::Info)->show();
                    return true;
                case KEY_F5: {
                    const auto* m = SimPlanner::get().lastMacro();
                    if (m) {
                        Engine::get().loadMacro(*m);
                        // Replay rate: match the macro / search TPS with the
                        // built-in bypass, or quantize to stock 240 Hz.
                        if (Settings::get().matchBotSearchTps() &&
                            std::abs(m->macroTps - sim::tps::kNativeTps) > 1e-6) {
                            Engine::get().setTpsOverride(true, m->macroTps);
                        } else {
                            Engine::get().setTpsOverride(false, sim::tps::kNativeTps);
                        }
                        Engine::get().playMacro();
                        Notification::create("FWA: playing macro", NotificationIcon::Success)->show();
                    }
                    return true;
                }
                case KEY_F6: {
                    const auto* m = SimPlanner::get().lastMacro();
                    if (m) {
                        sim::saveMacroAsGdr(*m, "fwa_export.gdr.json");
                        Notification::create("FWA: exported fwa_export.gdr.json", NotificationIcon::Success)->show();
                    }
                    return true;
                }
                case KEY_F7:
                    if (g_overlay) g_overlay->toggleHud();
                    return true;
                case KEY_F8: {
                    if (!g_hitborders) {
                        g_hitborders = HitborderView::create();
                    }
                    if (g_hitborders) {
                        // First toggle also builds the scene from the current
                        // world + the active in-memory macro trajectory.
                        g_hitborders->attachToLayer(GJBaseGameLayer::get());
                        const sim::World& world = Engine::get().world();
                        sim::PlayerState ps;
                        std::vector<sim::Vec2> traj;
                        std::vector<sim::ClickNode> clicks;
                        if (const auto* m = SimPlanner::get().lastMacro()) {
                            sim::ReplayOptions ro;
                            sim::ReplayResult rr = sim::replayMacro(world, *m, ro);
                            for (const auto& t : rr.trajectory) {
                                traj.push_back(sim::Vec2{t.x, t.y});
                            }
                            for (const auto& e : m->events) {
                                sim::ClickNode c;
                                c.down = e.down;
                                if (e.step < rr.trajectory.size()) {
                                    c.x = rr.trajectory[e.step].x;
                                    c.y = rr.trajectory[e.step].y;
                                }
                                clicks.push_back(c);
                            }
                            ps.x = rr.finalX;
                            ps.y = rr.finalY;
                        }
                        g_hitborders->setScene(world, &ps, &traj, &clicks);
                        g_hitborders->toggle();
                    }
                    return true;
                }
                default:
                    break;
            }
        }
        return CCKeyboardDispatcher::dispatchKeyboardMSG(key, down, repeat, timestamp);
    }
};

// ===========================================================================
// Geode entry
// ===========================================================================
$on_mod(Loaded) {
    log::info("FrameWindowAnalyzer v{} loaded", FWA_VERSION_STRING);

    // Flag a foreign TPS bypass / CBF mod so the TPS page can warn about
    // conflicting physics-rate changes. Matched by name (case-insensitive)
    // because mod IDs vary between authors; a false positive only shows a
    // note, so this is deliberately permissive.
    {
        auto lower = [](std::string_view sv) {
            std::string s(sv);
            std::transform(s.begin(), s.end(), s.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return s;
        };
        const std::string selfId = lower(Mod::get()->getID());
        for (Mod* mod : geode::Loader::get()->getAllMods()) {
            if (!mod) continue;
            const std::string id = lower(mod->getID());
            const std::string name = lower(mod->getName());
            if (id != selfId &&
                (id.find("bypass") != std::string::npos ||
                 id.find("cbf") != std::string::npos ||
                 name.find("bypass") != std::string::npos ||
                 name.find("cbf") != std::string::npos ||
                 name.find("click between frames") != std::string::npos)) {
                fwa::foreignBypassDetected = true;
                log::info("foreign TPS bypass / CBF mod detected: {}", std::string(mod->getID()));
                break;
            }
        }
    }

    // Restore the persisted TPS bypass state so a saved 6000 TPS setup keeps
    // its replay rate across launches.
    Engine::get().setTpsOverride(Settings::get().tpsBypassEnabled(),
                                 Settings::get().searchTps());

    // Publish the newest count report to the overlay automatically.
    SimPlanner::get().addOnFinished([]() {
        if (g_overlay) {
            g_overlay->setReport(SimPlanner::get().lastReport());
            g_overlay->setNanPrecision(SimPlanner::get().lastNanPrecision());
        }
    });

    // Auto-promote pathfinder solutions into the active macro (setting-gated
    // inside SimPlanner::startSolve) and keep the Hitborders view in sync.
    SimPlanner::get().setOnPathfindedPromoted([](const sim::MacroSequence& macro) {
        if (g_hitborders) {
            sim::ReplayOptions ro;
            sim::ReplayResult rr = sim::replayMacro(Engine::get().world(), macro, ro);
            std::vector<sim::Vec2> traj;
            traj.reserve(rr.trajectory.size());
            for (const auto& t : rr.trajectory) traj.push_back(sim::Vec2{t.x, t.y});
            std::vector<sim::ClickNode> clicks;
            for (const auto& e : macro.events) {
                sim::ClickNode c;
                c.down = e.down;
                if (e.step < rr.trajectory.size()) {
                    c.x = rr.trajectory[e.step].x;
                    c.y = rr.trajectory[e.step].y;
                }
                clicks.push_back(c);
            }
            sim::PlayerState ps;
            ps.x = rr.finalX;
            ps.y = rr.finalY;
            g_hitborders->setScene(Engine::get().world(), &ps, &traj, &clicks);
        }
        Notification::create(SimPlanner::get().pathfindedBadge().c_str(),
                            NotificationIcon::Success)->show();
    });
}
