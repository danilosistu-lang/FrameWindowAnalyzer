// ===========================================================================
// fwacli — FrameWindowAnalyzer standalone CLI.
//
// Zero Geode dependency. Subcommands:
//   count    <macro> [--pairs] [--cbf N] [--sweep W] [--json out] [--csv out]
//   solve    [--world synthetic|file] [--beam N] [--ticks N] [--out macro.gdr]
//   convert  <macro> --to <gdr|json> [--out file]
//   verify   <macro> [--world synthetic|file]
//   bench    [--candidates N] [--cpu] [--vulkan]
//   --self-test
// ===========================================================================

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "fwa/version.hpp"
#include "sim/macro_parsers.hpp"
#include "sim/window_counter.hpp"
#include "sim/tps.hpp"
#include "sim/dependent_pairs.hpp"
#include "sim/cbf_model.hpp"
#include "sim/search.hpp"
#include "sim/robust.hpp"
#include "sim/nan_precision.hpp"
#include "sim/hitborders.hpp"
#include "video_renderer.hpp"
#include "sim/synthetic.hpp"
#include "vulkan/vk_turbo_search.hpp"

namespace {

int g_failures = 0;
int g_checks = 0;

void check(bool cond, const char* what) {
    ++g_checks;
    if (cond) {
        std::printf("  [ PASS ] %s\n", what);
    } else {
        std::printf("  [ FAIL ] %s\n", what);
        ++g_failures;
    }
}

void section(const char* name) {
    std::printf("\n== %s ==\n", name);
}

void usage() {
    std::printf(
        "FrameWindowAnalyzer CLI v%s\n\n"
        "Usage: fwacli <command> [options]\n\n"
        "Commands:\n"
        "  count <macro>     Count frame windows + CBF sub-FP windows\n"
        "      --pairs         enable dependent pair search\n"
        "      --cbf N         CBF subdivisions (preset value or 64)\n"
        "      --sweep W       max tick sweep (preset value or 30)\n"
        "      --vulkan        attempt the Vulkan Turbo backend\n"
        "      --preset P      counting preset: fast|standard|nan|ultra|custom\n"
        "      --threads N     worker threads (0 = auto)\n"
        "      --json <file>   write JSON report\n"
        "      --csv <file>    write CSV report\n"
        "  solve             Run the APT-style pathfinder on a synthetic world\n"
        "      --beam N        beam width (default 150)\n"
        "      --ticks N       max ticks\n"
        "      --out <file>    write the solved macro as GDR JSON\n"
        "  convert <macro>   Convert any supported macro format\n"
        "      --to gdr|json   output format\n"
        "      --out <file>    output path (default stdout)\n"
        "  verify <macro>    Replay a macro on the synthetic verification world\n"
        "  nan <macro>       NaN Precision: sigma solve + 12-tier tally\n"
        "      --sigma MS      human jitter sigma0 (default 6.5 ms)\n"
        "      --target SEC    target completion time (default 86400 s)\n"
        "      --tiered-json   emit the full NaN JSON block\n"
        "      --macro-tps TPS interpret the macro at TPS (default: its own)\n"
        "      --search-tps TPS  pathfinder / replay rate (default 240)\n"
        "      --quantize-240    force the stock 240 Hz mapping\n"
        "      --rescale-tps TPS rescale the macro to TPS before counting\n"
        "  hitborders        Project the synthetic world's hitborders\n"
        "      --macro <file>  also project a macro's trajectory + click nodes\n"
        "      --csv <file>    write the shape list as CSV\n"
        "      --json <file>   write the shape list as JSON\n"
        "  bench             CPU-vs-Vulkan sweep benchmark\n"
        "      --candidates N  candidate count (default 4096)\n"
        "  --self-test       Run the full built-in verification suite\n"
        "  --version         Print version and exit\n",
        FWA_VERSION_STRING);
}

bool writeFile(const std::string& path, const std::string& data) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(data.data(), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(f);
}

// ---------------------------------------------------------------------------
// count
// ---------------------------------------------------------------------------
int cmdCount(int argc, char** argv) {
    std::string macroPath;
    bool pairs = false;
    bool vulkan = false;
    uint32_t cbf = 64;
    int32_t sweep = 30;
    uint32_t threads = 0;
    std::string jsonOut, csvOut;
    std::string presetKey;
    bool cbfSet = false, sweepSet = false, pairsSet = false;
    double macroTpsOpt = 0.0;   // 0 = keep the macro's own rate
    double searchTpsOpt = 0.0;  // 0 = keep the macro's own rate
    bool quantize240 = false;

    for (int i = 0; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--preset" && i + 1 < argc) presetKey = argv[++i];
        else if (a == "--macro-tps" && i + 1 < argc) macroTpsOpt = std::atof(argv[++i]);
        else if (a == "--search-tps" && i + 1 < argc) searchTpsOpt = std::atof(argv[++i]);
        else if (a == "--rescale-tps" && i + 1 < argc) macroTpsOpt = std::atof(argv[++i]);
        else if (a == "--quantize-240") quantize240 = true;
        else if (a == "--pairs") { pairs = true; pairsSet = true; }
        else if (a == "--vulkan") vulkan = true;
        else if (a == "--cbf" && i + 1 < argc) {
            cbf = static_cast<uint32_t>(std::atoi(argv[++i])); cbfSet = true;
        }
        else if (a == "--sweep" && i + 1 < argc) {
            sweep = std::atoi(argv[++i]); sweepSet = true;
        }
        else if (a == "--threads" && i + 1 < argc) threads = static_cast<uint32_t>(std::atoi(argv[++i]));
        else if (a == "--json" && i + 1 < argc) jsonOut = argv[++i];
        else if (a == "--csv" && i + 1 < argc) csvOut = argv[++i];
        else if (!a.empty() && a[0] != '-') macroPath = a;
    }

    sim::MacroSequence macro;
    std::string worldName = "synthetic (flat)";
    sim::World world = sim::makeFlatTestWorld(4000.0, false);

    if (!macroPath.empty()) {
        sim::MacroLoadResult load = sim::loadMacroFromFile(macroPath);
        if (!load.ok) {
            std::printf("error: %s\n", load.error.c_str());
            return 1;
        }
        macro = load.macro;
    } else {
        macro = sim::makeTestMacro(world, 0, 1);
        std::printf("(no macro given: using the built-in synthetic macro)\n");
    }

    // TPS handling: rescale (or reinterpret) the macro before counting.
    if (macroTpsOpt > 0.0) {
        macro.rescaleToTps(macroTpsOpt);
    }
    if (searchTpsOpt > 0.0 && searchTpsOpt != macro.macroTps &&
        searchTpsOpt != (macroTpsOpt > 0.0 ? macroTpsOpt : macro.macroTps)) {
        // --search-tps on `count` acts as the replay rate.
        macroTpsOpt = searchTpsOpt;
        macro.rescaleToTps(searchTpsOpt);
    }

    sim::WindowCountOptions opts;
    if (macroTpsOpt > 0.0) opts.replayTps = macroTpsOpt;
    opts.quantizeTo240 = quantize240;
    if (!presetKey.empty()) {
        sim::applyCountingPreset(sim::countingPresetFromKey(presetKey), opts);
        // Explicit switches override preset defaults.
        if (cbfSet)   opts.cbfSubdivisions = cbf;
        if (sweepSet) opts.maxWindowSweep = sweep;
        if (pairsSet) opts.includeDependentPairs = pairs;
        if (cbfSet || sweepSet || pairsSet) opts.preset = sim::CountingPreset::Custom;
    } else {
        opts.cbfSubdivisions = cbf;
        opts.maxWindowSweep = sweep;
        opts.includeDependentPairs = pairs;
        opts.preset = sim::detectMatchingPreset(opts);
    }
    opts.threadCount = threads;
    if (vulkan) opts.useVulkan = true;
    // A preset (or auto-detected config) may request Vulkan turbo on its own.
    vulkan = opts.useVulkan;

    // Optional Vulkan Turbo: used for the batch pre-pass; the counter always
    // CPU-verifies boundaries bit-exactly.
    fwa::vk::TurboSearch turbo;
    bool turboUp = false;
    if (vulkan) {
        turboUp = turbo.initialize();
        if (turboUp) {
            turbo.uploadWorld(world);
            std::printf("Vulkan Turbo: %s\n", turbo.deviceName().c_str());
        } else {
            std::printf("Vulkan Turbo unavailable (%s) - using CPU pool\n",
                        turbo.lastError().c_str());
        }
    }

    std::printf("macro: %zu events, format=%s, fps=%.1f, cbf=%s\n",
                macro.events.size(), sim::macroFormatName(macro.sourceFormat),
                macro.sourceFps, macro.hasCbfSubsteps ? "yes" : "no");
    std::printf("world: %s (%zu objects)\n", worldName.c_str(), world.objects.size());

    const auto t0 = std::chrono::steady_clock::now();
    sim::WindowCountReport rep = sim::countFrameWindows(world, macro, opts,
        [](double f, const std::string& stage) {
            std::printf("  [%3.0f%%] %s\n", f * 100.0, stage.c_str());
        });
    const auto t1 = std::chrono::steady_clock::now();
    rep.usedVulkanTurbo = turboUp;
    rep.computeDeviceName = turboUp ? turbo.deviceName() : "CPU pool";

    std::printf("\n--- Frame Window Report ---------------------------------\n");
    std::printf("Preset           : %s (%u HzP, +-%d ticks%s)\n",
                rep.presetName.c_str(),
                rep.cbfSubdivisions * 240u,
                opts.maxWindowSweep,
                opts.includeDependentPairs ? ", pairs" : ", no pairs");
    std::printf("TPS              : macro %.0f TPS%s, sweep +-%d steps (%.1f ms each way)\n",
                rep.macroTps,
                rep.quantizedTo240 ? " (quantized to 240 Hz)" : "",
                rep.sweepTicks,
                rep.macroTps > 0.0 ? rep.sweepTicks * 1000.0 / rep.macroTps : 0.0);
    std::printf("Completed        : %s (%llu ticks)\n",
                rep.macroCompleted ? "yes" : "NO", (unsigned long long)rep.totalTicks);
    std::printf("Inputs           : %u\n", rep.totalInputs);
    std::printf("CBF-Only Sub-FP  : %u\n", rep.cbfOnlyCount);
    std::printf("Sub-FP (CBF)     : %u\n", rep.subFpCount);
    std::printf("1f Frame-Perfect : %u\n", rep.framePerfect1fCount);
    std::printf("2-3f Tight       : %u\n", rep.tight2to3fCount);
    std::printf("Lenient          : %u\n", rep.lenientCount);
    if (rep.totalInputs > 0) {
        std::printf("Tightest input   : #%zu (%.4f tick CBF width)\n",
                    rep.tightestInputIndex, rep.minCbfWidthTicks);
    }
    std::printf("Elapsed          : %.2f ms (%.1f ms wall, %s)\n",
                rep.elapsedMs,
                std::chrono::duration<double, std::milli>(t1 - t0).count(),
                rep.computeDeviceName.c_str());
    if (!rep.pairs.empty()) {
        std::printf("Dependent pairs  : %zu", rep.pairs.size());
        size_t strict = 0;
        for (const auto& p : rep.pairs) strict += p.isStrictlyDependent ? 1 : 0;
        std::printf(" (%zu strictly dependent)\n", strict);
    }

    if (!jsonOut.empty()) {
        check(writeFile(jsonOut, sim::reportToJson(rep)),
              ("wrote " + jsonOut).c_str());
    }
    if (!csvOut.empty()) {
        check(writeFile(csvOut, sim::reportToCsv(rep)),
              ("wrote " + csvOut).c_str());
    }
    return 0;
}

// ---------------------------------------------------------------------------
// solve
// ---------------------------------------------------------------------------
int cmdSolve(int argc, char** argv) {
    uint32_t beam = 150;
    uint32_t ticks = 240u * 60u * 3u;
    std::string outPath;
    double searchTps = 240.0;
    bool quantize240 = false;
    double pressCost = 0.0;
    double minHoldMs = 4.0;

    for (int i = 0; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--beam" && i + 1 < argc) beam = static_cast<uint32_t>(std::atoi(argv[++i]));
        else if (a == "--ticks" && i + 1 < argc) ticks = static_cast<uint32_t>(std::atoi(argv[++i]));
        else if (a == "--out" && i + 1 < argc) outPath = argv[++i];
        else if (a == "--search-tps" && i + 1 < argc) searchTps = std::atof(argv[++i]);
        else if (a == "--quantize-240") quantize240 = true;
        else if (a == "--press-cost" && i + 1 < argc) pressCost = std::atof(argv[++i]);
        else if (a == "--min-hold-ms" && i + 1 < argc) minHoldMs = std::atof(argv[++i]);
    }

    sim::World world = sim::makeFlatTestWorld(4000.0, false);

    sim::SearchOptions opts;
    opts.beamWidth = beam;
    opts.maxTicks = ticks;
    opts.targetTps = sim::tps::clampTps(searchTps);
    opts.pressCost = pressCost;
    opts.minHoldMs = minHoldMs;
    opts.onLayer = [](uint32_t layer, size_t beamSize, double progress) {
        if (layer % 200 == 0) {
            std::printf("  layer %u  beam %zu  %.1f%%\n", layer, beamSize, progress * 100.0);
        }
    };

    std::printf("solving synthetic world (beam=%u, maxTicks=%u, tps=%.0f)...\n",
                beam, ticks, opts.targetTps);
    sim::SearchResult res = sim::searchPath(world, opts);

    std::printf("\nsolved=%s msg=%s\n", res.ok ? "yes" : "no", res.message.c_str());
    std::printf("ticks searched=%llu layers=%u restarts=%u wall=%.1f ms\n",
                (unsigned long long)res.ticksSearched, res.layersExpanded,
                res.restarts, res.elapsedMs);

    if (res.ok) {
        std::printf("macro events=%zu  macroTps=%.0f  real=%.3f s\n",
                    res.macro.events.size(), res.macro.macroTps,
                    res.macro.durationSeconds());
        // Verify the solution actually completes: at the search rate, and (when
        // quantizing) also as a stock 240 Hz macro.
        sim::ReplayOptions ro;
        sim::ReplayResult rr = sim::replayMacro(world, res.macro, ro);
        std::printf("verification: completed=%s ticks=%llu (%.3f s)\n",
                    rr.completed ? "yes" : "NO", (unsigned long long)rr.finalTick,
                    res.macro.macroTps > 0.0
                        ? static_cast<double>(rr.finalTick) / res.macro.macroTps
                        : 0.0);

        if (quantize240) {
            sim::MacroSequence q = res.macro;
            q.quantizeTo240();
            sim::ReplayOptions qo;
            sim::ReplayResult qr = sim::replayMacro(world, q, qo);
            std::printf("quantized->240: completed=%s ticks=%llu\n",
                        qr.completed ? "yes" : "NO", (unsigned long long)qr.finalTick);
        }

        if (!outPath.empty()) {
            check(sim::saveMacroAsGdr(res.macro, outPath), ("wrote " + outPath).c_str());
        }
    }
    return res.ok ? 0 : 1;
}

// ---------------------------------------------------------------------------
// convert
// ---------------------------------------------------------------------------
int cmdConvert(int argc, char** argv) {
    std::string macroPath;
    std::string to = "gdr";
    std::string out;

    for (int i = 0; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--to" && i + 1 < argc) to = argv[++i];
        else if (a == "--out" && i + 1 < argc) out = argv[++i];
        else if (!a.empty() && a[0] != '-') macroPath = a;
    }
    if (macroPath.empty()) {
        std::printf("error: convert needs an input macro path\n");
        return 1;
    }

    sim::MacroLoadResult load = sim::loadMacroFromFile(macroPath);
    if (!load.ok) {
        std::printf("error: %s\n", load.error.c_str());
        return 1;
    }

    std::printf("detected format: %s (%zu events, fps %.1f, cbf=%s)\n",
                sim::macroFormatName(load.macro.sourceFormat), load.macro.events.size(),
                load.macro.sourceFps, load.macro.hasCbfSubsteps ? "yes" : "no");

    if (to == "json") {
        const std::string data = sim::macroToJson(load.macro);
        if (out.empty()) { std::printf("%s\n", data.c_str()); return 0; }
        return writeFile(out, data) ? 0 : 1;
    }

    // GDR
    if (out.empty()) {
        const std::string tmp = "converted.gdr.json";
        if (!sim::saveMacroAsGdr(load.macro, tmp)) return 1;
        std::ifstream f(tmp);
        std::printf("%s", std::string((std::istreambuf_iterator<char>(f)),
                                       std::istreambuf_iterator<char>()).c_str());
        std::remove(tmp.c_str());
        return 0;
    }
    if (!sim::saveMacroAsGdr(load.macro, out)) {
        std::printf("error: cannot write %s\n", out.c_str());
        return 1;
    }
    std::printf("wrote %s\n", out.c_str());
    return 0;
}

// ---------------------------------------------------------------------------
// verify
// ---------------------------------------------------------------------------
int cmdVerify(int argc, char** argv) {
    std::string macroPath;
    for (int i = 0; i < argc; ++i) {
        const std::string a = argv[i];
        if (!a.empty() && a[0] != '-') macroPath = a;
    }

    sim::World world = sim::makeFlatTestWorld(4000.0, false);
    sim::MacroSequence macro;
    if (macroPath.empty()) {
        macro = sim::makeTestMacro(world, 0, 1);
        std::printf("(no macro given: verifying the built-in synthetic macro)\n");
    } else {
        sim::MacroLoadResult load = sim::loadMacroFromFile(macroPath);
        if (!load.ok) { std::printf("error: %s\n", load.error.c_str()); return 1; }
        macro = load.macro;
    }

    sim::ReplayOptions ro;
    ro.recordSnapshots = false;
    ro.recordTrajectory = true;
    sim::ReplayResult r = sim::replayMacro(world, macro, ro);

    std::printf("format      : %s\n", sim::macroFormatName(macro.sourceFormat));
    std::printf("events      : %zu\n", macro.events.size());
    std::printf("ticks       : %llu\n", (unsigned long long)r.finalTick);
    std::printf("completed   : %s\n", r.completed ? "yes" : "no");
    std::printf("died        : %s", r.died ? "yes" : "no");
    if (r.died) std::printf(" (tick %llu)", (unsigned long long)r.deathTick);
    std::printf("\nfinal pos   : (%.1f, %.1f)\n", r.finalX, r.finalY);

    // Determinism: replay twice, compare trajectories.
    sim::ReplayResult r2 = sim::replayMacro(world, macro, ro);
    bool identical = r.trajectory.size() == r2.trajectory.size();
    if (identical) {
        for (size_t i = 0; i < r.trajectory.size(); ++i) {
            if (r.trajectory[i].x != r2.trajectory[i].x ||
                r.trajectory[i].y != r2.trajectory[i].y) { identical = false; break; }
        }
    }
    std::printf("determinism : %s\n", identical ? "bit-exact" : "MISMATCH");
    return r.died ? 2 : 0;
}

// ---------------------------------------------------------------------------
// bench
// ---------------------------------------------------------------------------
int cmdBench(int argc, char** argv) {
    uint32_t candidates = 4096;
    for (int i = 0; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--candidates" && i + 1 < argc) candidates = static_cast<uint32_t>(std::atoi(argv[++i]));
    }

    sim::World world = sim::makeFlatTestWorld(4000.0, false);
    sim::MacroSequence macro = sim::makeTestMacro(world, 0, 1);

    sim::ReplayOptions ro;
    sim::ReplayResult base = sim::replayMacro(world, macro, ro);
    const std::vector<uint8_t> buttons = macro.toTickButtons(3000);

    // Build sweep candidates around the first jump.
    std::vector<fwa::vk::WindowCandidate> cands;
    cands.reserve(candidates);
    for (uint32_t i = 0; i < candidates; ++i) {
        fwa::vk::WindowCandidate c;
        c.id = i;
        c.stepA = 449;
        c.deltaA = static_cast<int32_t>(i % 61) - 30;
        c.horizonTicks = 60;
        c.down = true;
        cands.push_back(c);
    }

    // CPU pool
    std::vector<fwa::vk::WindowCandidateResult> cpuRes;
    const auto t0 = std::chrono::steady_clock::now();
    fwa::vk::cpuWindowSweep(world, base.snapshots, buttons, cands, cpuRes, 0);
    const auto t1 = std::chrono::steady_clock::now();

    size_t cpuSurv = 0;
    for (const auto& r : cpuRes) cpuSurv += r.survived ? 1 : 0;

    std::printf("CPU pool     : %u candidates in %.2f ms (%zu survived)\n",
                candidates,
                std::chrono::duration<double, std::milli>(t1 - t0).count(), cpuSurv);

    // Vulkan
    fwa::vk::TurboSearch turbo;
    if (turbo.initialize()) {
        turbo.uploadWorld(world);

        std::vector<fwa::vk::SnapshotGPU> snaps;
        for (const auto& s : base.snapshots) {
            fwa::vk::SnapshotGPU g{};
            g.pos[0] = static_cast<float>(s.game.p1.s.x);
            g.pos[1] = static_cast<float>(s.game.p1.s.y);
            g.pos[2] = static_cast<float>(s.game.p1.s.vx);
            g.pos[3] = static_cast<float>(s.game.p1.s.vy);
            g.state[0] = static_cast<float>(s.game.p1.s.mode);
            g.state[1] = static_cast<float>(s.game.p1.s.speed);
            g.state[2] = (s.game.p1.s.gravity ? 1.0f : 0.0f) + (s.game.p1.s.mini ? 2.0f : 0.0f);
            g.meta[0] = static_cast<float>(s.tick);
            g.meta[1] = static_cast<float>(s.game.effects.timeWarp);
            g.meta[2] = s.game.p1.s.onGround ? 1.0f : 0.0f;
            snaps.push_back(g);
        }

        std::vector<fwa::vk::WindowCandidateResult> gpuRes;
        const auto t2 = std::chrono::steady_clock::now();
        bool ok = turbo.dispatchWindowSweep(snaps, cands, gpuRes);
        const auto t3 = std::chrono::steady_clock::now();

        if (ok) {
            size_t gpuSurv = 0;
            for (const auto& r : gpuRes) gpuSurv += r.survived ? 1 : 0;
            std::printf("Vulkan Turbo : %u candidates in %.2f ms (%zu survived) on %s\n",
                        candidates,
                        std::chrono::duration<double, std::milli>(t3 - t2).count(),
                        gpuSurv, turbo.deviceName().c_str());

            // Parity: GPU is broad-phase; every GPU survivor is CPU-verified.
            size_t agree = 0, verified = 0, mismatches = 0;
            for (size_t i = 0; i < cands.size() && i < gpuRes.size(); ++i) {
                if (gpuRes[i].survived) {
                    ++verified;
                    const bool cpuTrue = fwa::vk::TurboSearch::cpuVerifyWindow(
                        world, base.snapshots, buttons, cands[i]);
                    if (cpuTrue) ++agree; else ++mismatches;
                }
            }
            std::printf("CPU verify   : %zu survivors checked, %zu confirmed, %zu rejected\n",
                        verified, agree, mismatches);
        } else {
            std::printf("Vulkan dispatch failed: %s\n", turbo.lastError().c_str());
        }
    } else {
        std::printf("Vulkan Turbo : unavailable (%s)\n", turbo.lastError().c_str());
    }
    return 0;
}

// ---------------------------------------------------------------------------
// --self-test
// ---------------------------------------------------------------------------
int cmdSelfTest() {
    std::printf("FrameWindowAnalyzer self-test v%s\n", FWA_VERSION_STRING);

    // -----------------------------------------------------------------
    section("1. Deterministic physics");
    {
        sim::World w = sim::makeFlatTestWorld(4000.0, false);
        sim::MacroSequence m = sim::makeTestMacro(w, 0, 1);

        sim::ReplayOptions ro;
        ro.recordSnapshots = false;
        sim::ReplayResult a = sim::replayMacro(w, m, ro);
        sim::ReplayResult b = sim::replayMacro(w, m, ro);

        check(a.completed, "synthetic macro completes the level");
        check(a.finalTick == b.finalTick && a.finalX == b.finalX && a.finalY == b.finalY,
              "replays are bit-exact across runs");

        // gdRound3 behaviour
        check(sim::gdRound3(1.00049) == 1.0 && sim::gdRound3(1.0005) == 1.001,
              "gdRound3 rounds at 1e-3 like setYVelocity");

        // LCG determinism
        sim::Lcg r1, r2;
        r1.seed(42); r2.seed(42);
        bool lcgOk = true;
        for (int i = 0; i < 16; ++i) lcgOk &= r1.next15() == r2.next15();
        check(lcgOk, "MSVC LCG is deterministic");

        // Speed constants
        sim::Player p;
        p.s.speed = static_cast<uint8_t>(sim::Speed::Fast);
        const double v = p.speedUnitsPerTick();
        check(std::abs(v - (sim::kSpeedFast * sim::kBaseSpeedMult * 0.25)) < 1e-12,
              "fast speed integrates at 1.1100000 * 5.7700019 * 0.25 per tick");
    }

    // -----------------------------------------------------------------
    section("2. All 8 macro parsers (encode -> decode round-trip)");
    {
        sim::World w = sim::makeFlatTestWorld(4000.0, false);
        sim::MacroSequence src = sim::makeTestMacro(w, 0, 1);

        const char* names[8] = {"GDR", "Silicate", "xdBot", "ReplayEngine",
                                "MegaHack", "Echo", "zBot", "TASBot"};
        for (int fmt = 1; fmt <= 8; ++fmt) {
            std::vector<uint8_t> bytes = sim::encodeMacroForTest(src, fmt);
            check(!bytes.empty(), (std::string(names[fmt - 1]) + " encoder produced bytes").c_str());

            sim::MacroLoadResult r = sim::loadMacroFromBytes(bytes.data(), bytes.size(), "");
            check(r.ok, (std::string(names[fmt - 1]) + " parses").c_str());
            if (!r.ok) continue;
            check(r.macro.events.size() == src.events.size(),
                  (std::string(names[fmt - 1]) + " event count matches").c_str());

            bool same = r.macro.events.size() == src.events.size();
            for (size_t i = 0; same && i < src.events.size(); ++i) {
                same = r.macro.events[i].step == src.events[i].step &&
                       r.macro.events[i].down == src.events[i].down &&
                       r.macro.events[i].player2 == src.events[i].player2;
            }
            check(same, (std::string(names[fmt - 1]) + " decoded events match").c_str());
        }
    }

    // -----------------------------------------------------------------
    section("3. CBF sub-step model");
    {
        sim::World w = sim::makeFlatTestWorld(4000.0, false);
        sim::Game g0;
        g0.reset(w);

        // alpha == 0.0 must equal a plain tick step with the new buttons.
        sim::Game g1 = g0, g2 = g0;
        sim::stepTick(g1, 1);
        sim::stepTickSubstep(g2, 0, 1, 0.0);
        check(g1.p1.s.x == g2.p1.s.x && g1.p1.s.y == g2.p1.s.y &&
              g1.p1.s.vy == g2.p1.s.vy, "alpha=0 delegates to stepTick");

        // alpha in (0,1) should differ from both plain states.
        sim::Game g3 = g0;
        sim::stepTickSubstep(g3, 0, 1, 0.5);
        check(std::abs(g3.p1.s.y - g1.p1.s.y) > 1e-9,
              "alpha=0.5 produces a distinct sub-step state");
        check(g3.tick == g0.tick + 1, "sub-step advances exactly one tick");
    }

    // -----------------------------------------------------------------
    section("4. Frame window counting");
    {
        sim::World w = sim::makeFlatTestWorld(4000.0, false);
        sim::MacroSequence m = sim::makeTestMacro(w, 0, 1);

        sim::WindowCountOptions opts;
        opts.maxWindowSweep = 20;
        opts.cbfSubdivisions = 32;
        opts.includeDependentPairs = false;

        sim::WindowCountReport rep = sim::countFrameWindows(w, m, opts);
        check(rep.macroCompleted, "counter: macro completes");
        check(rep.totalInputs == 10, "counter: 10 inputs counted");

        uint32_t classified = rep.cbfOnlyCount + rep.subFpCount + rep.framePerfect1fCount +
                              rep.tight2to3fCount + rep.lenientCount;
        check(classified == rep.totalInputs, "counter: every input classified");

        bool windowsOk = true;
        for (const auto& in : rep.inputs) {
            if (in.earliestValidStep > in.latestValidStep) windowsOk = false;
            if (in.cbfEarliestExactTick > in.cbfLatestExactTick) windowsOk = false;
        }
        check(windowsOk, "counter: windows are ordered");

        const std::string json = sim::reportToJson(rep);
        check(json.find("\"totalInputs\"") != std::string::npos,
              "counter: JSON report serializes");
        const std::string csv = sim::reportToCsv(rep);
        check(csv.rfind("preset,index,step", 0) == 0,
              "counter: CSV report serializes");
    }

    // -----------------------------------------------------------------
    section("5. Dependent pair geometry");
    {
        sim::DependentPairResult r;
        // 7x7 diamond with a solid core: rows 0..6 have run lengths
        // 1,3,5,7,5,3,1. The center cell (3,3) is the unique Chebyshev center.
        r.gridWidth = 7; r.gridHeight = 7;
        r.minDeltaA = -3; r.maxDeltaA = 3;
        r.minDeltaB = -3; r.maxDeltaB = 3;
        r.validityGrid.assign(49, 0);
        const int runs[7] = {1, 3, 5, 7, 5, 3, 1};
        for (int row = 0; row < 7; ++row) {
            const int start = (7 - runs[row]) / 2;
            for (int k = 0; k < runs[row]; ++k) {
                r.validityGrid[row * 7 + start + k] = 1;
            }
        }
        const bool strict = sim::classifyStrictDependence(r);
        check(strict, "diamond grid classified as strictly dependent");
        check(r.couplingStrength > 0.0, "coupling strength computed");
        sim::computeChebyshevCenter(r);
        check(r.optimalDeltaA == 0 && r.optimalDeltaB == 0,
              "Chebyshev center picks the grid center of the diamond");

        sim::DependentPairResult rect;
        rect.gridWidth = 4; rect.gridHeight = 3;
        rect.minDeltaA = 0; rect.maxDeltaA = 3;
        rect.minDeltaB = 0; rect.maxDeltaB = 2;
        rect.validityGrid.assign(12, 1); // full rectangle
        sim::classifyStrictDependence(rect);
        check(!rect.isStrictlyDependent, "full rectangle is independent");
        sim::computeLargestRectangle(rect);
        check(rect.safeRectMinDeltaA == 0 && rect.safeRectMaxDeltaA == 3 &&
              rect.safeRectMinDeltaB == 0 && rect.safeRectMaxDeltaB == 2,
              "largest rectangle covers the full grid");
    }

    // -----------------------------------------------------------------
    section("6. Beam-search pathfinder");
    {
        sim::World w = sim::makeFlatTestWorld(4000.0, false);
        sim::SearchOptions opts;
        opts.beamWidth = 48;
        opts.maxTicks = 240u * 60u * 2u;

        sim::SearchResult res = sim::searchPath(w, opts);
        check(res.ok, "pathfinder solves the synthetic world");
        if (res.ok) {
            sim::ReplayOptions ro;
            ro.recordSnapshots = false;
            sim::ReplayResult rr = sim::replayMacro(w, res.macro, ro);
            check(rr.completed, "pathfinder solution replays to completion");
        }

        // Regression: the swapped k4 halves in decodeLevelString() once
        // produced exactly this world -- one decoration parsed from the
        // header at (15,15) with levelLength 315 -- and searchPath()
        // reported ok with 0 events in ~0 ms. Degenerate worlds must
        // fail fast, never report a fake instant solution.
        {
            sim::World bogus; // defaults: start (0,0), cube, normal speed
            sim::ObjectDef deco;
            deco.id = 0; deco.kind = sim::ObjectKind::Decoration;
            deco.x = 15.f; deco.y = 15.f; deco.w = 30.f; deco.h = 30.f;
            bogus.objects.push_back(deco);
            bogus.header.levelLength = 315.0;
            sim::SearchResult bad = sim::searchPath(bogus, opts);
            check(!bad.ok, "search rejects decoration-only world (was: 0 inputs in 0s)");
            check(bad.macro.events.empty(), "rejected degenerate world emits no macro");

            sim::SearchResult empty = sim::searchPath(sim::World{}, opts);
            check(!empty.ok, "search rejects an empty world");

            sim::World behind = sim::makeFlatTestWorld(4000.0, false);
            behind.header.startX = 10000.0; // end line at/behind the start
            sim::SearchResult be = sim::searchPath(behind, opts);
            check(!be.ok, "search rejects a world whose end is behind the start");
        }

        // A valid flat world can complete without any button transition. Keep
        // that solution, but preserve its simulated timeline instead of
        // collapsing it to an empty macro with a zero-second duration.
        {
            sim::World idleWorld;
            idleWorld.header.startX = 0.0;
            idleWorld.header.startY = 15.0;
            idleWorld.header.startSpeed = 1;
            idleWorld.header.levelLength = 1000.0;
            sim::ObjectDef floor;
            floor.id = 1;
            floor.kind = sim::ObjectKind::Solid;
            floor.x = 500.0f;
            floor.y = -30.0f;
            floor.w = 1000.0f;
            floor.h = 60.0f;
            idleWorld.objects.push_back(floor);
            idleWorld.buildSpatialIndex();
            idleWorld.buildGroupIndex();

            sim::SearchOptions idleOpts;
            idleOpts.beamWidth = 8;
            idleOpts.maxTicks = 1000;
            idleOpts.threads = 1;
            sim::SearchResult idle = sim::searchPath(idleWorld, idleOpts);
            check(idle.ok, "valid no-input world still solves");
            check(idle.macro.events.empty(), "no-input solution remains event-free");
            check(idle.macro.spanTicks() > 0, "no-input solution retains its timeline");
            check(idle.macro.durationSeconds() > 0.0,
                  "no-input solution has a nonzero duration");

            if (idle.ok) {
                sim::ReplayOptions ro;
                ro.recordSnapshots = false;
                ro.recordTrajectory = false;
                sim::ReplayResult replay = sim::replayMacro(idleWorld, idle.macro, ro);
                check(replay.completed && replay.finalTick == idle.macro.spanTicks(),
                      "no-input macro replays for its recorded duration");
            }

            if (idle.ok && idle.macro.endStep) {
                sim::MacroSequence highRate = idle.macro;
                highRate.rescaleToTps(6000.0);
                check(std::abs(highRate.durationSeconds() - idle.macro.durationSeconds()) < 1e-9,
                      "no-input duration survives TPS rescaling");
                highRate.quantizeTo240();
                check(highRate.spanTicks() == idle.macro.spanTicks(),
                      "no-input timeline survives quantization to 240 Hz");
            }
        }
    }

    // -----------------------------------------------------------------
    section("7. Robustifier (window centering)");
    {
        sim::World w = sim::makeFlatTestWorld(4000.0, false);
        sim::MacroSequence m = sim::makeTestMacro(w, 0, 1);

        sim::RobustifyOptions ro;
        ro.maxShiftTicks = 4;
        sim::MacroSequence centered = sim::robustifyPlan(w, m, ro);

        sim::ReplayOptions rr;
        rr.recordSnapshots = false;
        sim::ReplayResult checkRun = sim::replayMacro(w, centered, rr);
        check(checkRun.completed, "centered macro still completes");
    }

    // -----------------------------------------------------------------
    section("8. Vulkan Turbo backend + CPU parity");
    {
        fwa::vk::TurboSearch turbo;
        const bool up = turbo.initialize();
        check(up, "Vulkan context initialises (skips if no driver present)");

        if (up) {
            std::printf("         device: %s\n", turbo.deviceName().c_str());

            sim::World w = sim::makeFlatTestWorld(4000.0, false);
            turbo.uploadWorld(w);

            sim::MacroSequence m = sim::makeTestMacro(w, 0, 1);
            sim::ReplayOptions ro;
            sim::ReplayResult base = sim::replayMacro(w, m, ro);
            const std::vector<uint8_t> buttons = m.toTickButtons(3000);

            std::vector<fwa::vk::SnapshotGPU> snaps;
            for (const auto& s : base.snapshots) {
                fwa::vk::SnapshotGPU g{};
                g.pos[0] = static_cast<float>(s.game.p1.s.x);
                g.pos[1] = static_cast<float>(s.game.p1.s.y);
                g.pos[3] = static_cast<float>(s.game.p1.s.vy);
                g.state[0] = static_cast<float>(s.game.p1.s.mode);
                g.state[1] = static_cast<float>(s.game.p1.s.speed);
                g.meta[0] = static_cast<float>(s.tick);
                g.meta[1] = static_cast<float>(s.game.effects.timeWarp);
                g.meta[2] = s.game.p1.s.onGround ? 1.0f : 0.0f;
                snaps.push_back(g);
            }

            std::vector<fwa::vk::WindowCandidate> cands;
            for (int32_t d = -10; d <= 10; ++d) {
                fwa::vk::WindowCandidate c;
                c.id = static_cast<uint32_t>(d + 10);
                c.stepA = 449;
                c.deltaA = d;
                c.horizonTicks = 40;
                c.down = true;
                cands.push_back(c);
            }

            std::vector<fwa::vk::WindowCandidateResult> gpuRes;
            bool dispatched = turbo.dispatchWindowSweep(snaps, cands, gpuRes);
            check(dispatched, "window_sweep compute dispatch succeeds");

            if (dispatched) {
                // CPU bit-exact re-verification of every GPU verdict.
                size_t agree = 0;
                for (size_t i = 0; i < cands.size() && i < gpuRes.size(); ++i) {
                    const bool cpu = fwa::vk::TurboSearch::cpuVerifyWindow(
                        w, base.snapshots, buttons, cands[i]);
                    if (cpu == gpuRes[i].survived) ++agree;
                }
                std::printf("         GPU/CPU verdict agreement: %zu/%zu\n", agree, cands.size());
                // The GPU pass is a broad-phase pre-filter; the CPU verifier is
                // authoritative. Near-boundary candidates may legitimately
                // differ, so we require >= 90% agreement.
                check(agree * 10 >= cands.size() * 9,
                      "GPU sweep agrees with bit-exact CPU verifier (>=90%)");
            }
        }
    }

    // -----------------------------------------------------------------
    section("9. Counting precision presets");
    {
        using sim::CountingPreset;
        const sim::CountingPresetConfig& fast = sim::countingPresetConfig(CountingPreset::FastPreview);
        check(fast.baseTickRate == 240 && fast.cbfSubdivisions == 4 &&
              fast.effectivePollingHz == 960 && fast.sweepRadiusTicks == 12 &&
              !fast.dependentPairSearch && fast.vulkanTurbo,
              "preset: Fast/Preview = 240Hz, 4 sub (960 HzP), +-12, pairs off, Vulkan");

        const sim::CountingPresetConfig& std_ = sim::countingPresetConfig(CountingPreset::Standard);
        check(std_.cbfSubdivisions == 10 && std_.effectivePollingHz == 2400 &&
              std_.sweepRadiusTicks == 24 && std_.dependentPairSearch &&
              std_.maxPairGapTicks == 90 && std_.vulkanTurbo && !std_.dpChainOptimization,
              "preset: Standard = 10 sub (2,400 HzP), +-24, pairs gap 90, Vulkan");

        const sim::CountingPresetConfig& nan_ = sim::countingPresetConfig(CountingPreset::NaNPrecision);
        check(nan_.cbfSubdivisions == 10 && nan_.sweepRadiusTicks == 30 &&
              nan_.dependentPairSearch && nan_.maxPairGapTicks == 180 &&
              nan_.dpChainOptimization && nan_.vulkanTurbo && nan_.cpuBitExactVerify,
              "preset: NaN Precision = 2,400 HzP, +-30, full pairs + DP chain, GPU+CPU");

        const sim::CountingPresetConfig& ultra_ = sim::countingPresetConfig(CountingPreset::UltraSubFp);
        check(ultra_.cbfSubdivisions == 80 && ultra_.effectivePollingHz == 19200 &&
              ultra_.sweepRadiusTicks == 36 && ultra_.subStepPairRefinement,
              "preset: Ultra Sub-FP = 80 sub (19,200 HzP), +-36, sub-step refinement");

        sim::WindowCountOptions o;
        sim::applyCountingPreset(CountingPreset::NaNPrecision, o);
        check(o.cbfSubdivisions == 10 && o.maxWindowSweep == 30 &&
              o.maxPairGapTicks == 180 && o.dpChainOptimization,
              "preset: apply writes CBF/sweep/pairs/chain fields");
        o.cbfSubdivisions = 128;  // "user moved a slider"
        check(sim::detectMatchingPreset(o) == CountingPreset::Custom,
              "preset: editing a slider flips the label to Custom");

        sim::WindowCountOptions o2;
        sim::applyCountingPreset(CountingPreset::Standard, o2);
        check(sim::detectMatchingPreset(o2) == CountingPreset::Standard,
              "preset: untouched Standard round-trips through detect");
        for (uint32_t i = 0; i < sim::kCountingPresetCount; ++i) {
            sim::WindowCountOptions oo;
            sim::applyCountingPreset(sim::countingPresetAt(i).preset, oo);
            if (sim::countingPresetAt(i).preset == CountingPreset::Custom) continue;
            check(oo.cbfSubdivisions >= 1 && oo.cbfSubdivisions <= 128 &&
                  oo.maxWindowSweep >= 1,
                  "preset: every non-custom config is valid");
        }

        // Custom subdivisions range is 1..128 (clamped by the UI layer).
        check(sim::countingPresetFromKey("ultra") == CountingPreset::UltraSubFp &&
              sim::countingPresetFromKey("fast") == CountingPreset::FastPreview &&
              sim::countingPresetFromKey("garbage") == CountingPreset::Custom,
              "preset: CLI keys resolve");
    }

    // -----------------------------------------------------------------
    section("10. NaN Precision (sigma solve + tiers)");
    {
        // 12-tier table sanity.
        check(sim::kNanTierCount == 12, "nan: exactly 12 CBF buckets");
        const sim::NanTier& t0 = sim::nanTier(0);
        const sim::NanTier& tBig = sim::nanTier(9);
        check(std::string(t0.legendLabel) == "0-1 Frames (>240Hz FP) (0.0-4.2ms)",
              "nan: narrowest tier label matches spec");
        check(std::string(tBig.legendLabel) == "8-10 Frames (<24Hz FP) (37.5-45.8ms)",
              "nan: <24Hz FP legend row matches spec");
        check(std::abs(t0.maxMs - 1000.0 / 240.0) < 1e-9,
              "nan: tier ms edges derive from 240Hz ticks");

        // Classification boundaries.
        check(sim::nanTierForWidthTicks(0.5) == 0, "nan: 0.5 tick -> tier 0-1");
        check(sim::nanTierForWidthTicks(9.5) == 9, "nan: 9.5 ticks -> 8-10 frame block");
        check(sim::nanTierForWidthTicks(500.0) == 11, "nan: huge width -> top tier");

        // Window probability: monotonic in sigma and width.
        check(sim::nanWindowProbability(10.0, 1.0) > sim::nanWindowProbability(10.0, 5.0),
              "nan: p decreases as sigma grows");
        check(sim::nanWindowProbability(20.0, 3.0) > sim::nanWindowProbability(10.0, 3.0),
              "nan: p increases with window width");
        check(std::abs(sim::nanWindowProbability(4.0, 1.0) -
                       std::erf(4.0 / (2.0 * std::sqrt(2.0)) * 1.0)) < 1e-12,
              "nan: p matches erf(w / (2 sqrt2 sigma))");

        // Expected-completion monotonicity + nerve > raw.
        std::vector<double> widths = {4.0, 12.0, 40.0, 80.0, 6.0, 25.0, 55.0};
        sim::NanPrecisionParams np;
        const double eFast = sim::nanExpectedCompletionSec(widths, np, 1.0, false);
        const double eSlow = sim::nanExpectedCompletionSec(widths, np, 40.0, false);
        check(eFast < eSlow, "nan: E[T] increases with execution sigma");
        const double rawE = sim::nanExpectedCompletionSec(widths, np, 8.0, false);
        const double nerveE = sim::nanExpectedCompletionSec(widths, np, 8.0, true);
        check(nerveE > rawE, "nan: nerve inflation worsens E[T] vs raw");

        // Real report path: solve on a genuinely tight world.
        sim::World w = sim::makeFlatTestWorld(4000.0, true);
        sim::MacroSequence m = sim::makeTestMacro(w, 0, 1);
        sim::WindowCountOptions wo;
        sim::applyCountingPreset(sim::CountingPreset::NaNPrecision, wo);
        wo.cbfSubdivisions = 10;
        sim::WindowCountReport rep = sim::countFrameWindows(w, m, wo);

        sim::NanPrecisionResult nr = sim::computeNanPrecision(rep, np);
        check(nr.totalInputs == rep.inputs.size(), "nan: covers every input");
        check(nr.nerveInflatedSigmaPerSec > 0.0 && nr.rawPrecisionSigmaPerSec > 0.0,
              "nan: emits sigma/s readouts");
        check(nr.nerveSigma0Ms >= np.sigmaSearchLoMs &&
              nr.nerveSigma0Ms <= np.sigmaSearchHiMs,
              "nan: solved sigma stays inside the [0.001, 200] ms bracket");
        // The solve targets E[T] == target: verify by re-evaluating at the
        // solved sigma (only when the bracket was actually interior).
        const double etAtSolved =
            sim::nanExpectedCompletionSec(
                [&] {
                    std::vector<double> w2;
                    for (const auto& in : rep.inputs) {
                        w2.push_back(sim::nanWidthToMs(
                            std::max<double>(in.cbfWidthTicks,
                                             static_cast<double>(in.frameWindowWidth))));
                    }
                    return w2;
                }(),
                np, nr.nerveSigma0Ms, true);
        check(std::abs(etAtSolved - np.targetCompletionSec) <
                  0.02 * np.targetCompletionSec ||
              nr.clampedAtUpperBound,
              "nan: solved sigma reproduces the target completion time");
        uint32_t tierSum = 0;
        for (uint32_t i = 0; i < sim::kNanTierCount; ++i) tierSum += nr.tiers[i].inputs;
        check(tierSum == nr.totalInputs && nr.totalInputs > 0,
              "nan: 12-tier tally sums to total inputs");
        check(std::abs(nr.tiers[11].cumulativeFraction - 1.0) < 1e-9,
              "nan: stacked sidebar fractions reach 1.0");
        check(!nr.legendRows().empty() &&
              nr.legendRows().size() == sim::kNanTierCount,
              "nan: legend card rows generated");
        const std::string nj = sim::nanPrecisionToJson(nr);
        check(nj.find("nerveInflatedSigmaPerSec") != std::string::npos &&
              nj.find("\"tiers\"") != std::string::npos,
              "nan: JSON export contains sigma/s + tiers");
    }

    // -----------------------------------------------------------------
    section("11. Hitborders classification + projection");
    {
        sim::ObjectDef solid;
        solid.kind = sim::ObjectKind::Solid;
        sim::ObjectDef spike;
        spike.kind = sim::ObjectKind::Hazard;
        sim::ObjectDef orb;
        orb.kind = sim::ObjectKind::Orb;
        sim::ObjectDef pad;
        pad.kind = sim::ObjectKind::Pad;
        sim::ObjectDef portal;
        portal.kind = sim::ObjectKind::Portal;
        sim::ObjectDef trig;
        trig.kind = sim::ObjectKind::Trigger;
        sim::ObjectDef deco;
        deco.kind = sim::ObjectKind::Decoration;
        sim::ObjectDef wall;
        wall.kind = sim::ObjectKind::EndWall;

        check(sim::classifyHitborderRole(solid) == sim::HitborderRole::Standable,
              "hitborders: solids are standable (Blue)");
        check(sim::classifyHitborderRole(spike) == sim::HitborderRole::Lethal,
              "hitborders: hazards are lethal (Red)");
        check(sim::classifyHitborderRole(wall) == sim::HitborderRole::Lethal,
              "hitborders: end wall is lethal (Red)");
        check(sim::classifyHitborderRole(orb) == sim::HitborderRole::Interactable &&
              sim::classifyHitborderRole(pad) == sim::HitborderRole::Interactable &&
              sim::classifyHitborderRole(portal) == sim::HitborderRole::Interactable,
              "hitborders: orbs/pads/portals are interactable (Green)");
        check(sim::classifyHitborderRole(trig) == sim::HitborderRole::Interactable,
              "hitborders: collision triggers are interactable (Green)");
        check(sim::classifyHitborderRole(deco) == sim::HitborderRole::Decoration,
              "hitborders: decorations are skipped");

        // Exact palette.
        check(sim::kHbRed.rgba() == 0xE61919FFu && sim::kHbRedOutline.rgba() == 0xFF3333FFu,
              "hitborders: lethal palette is #E61919 / #FF3333");
        check(sim::kHbBlue.rgba() == 0x1A4DFFFFu && sim::kHbBlueOutline.rgba() == 0x4D79FFFFu,
              "hitborders: solid palette is #1A4DFF / #4D79FF");
        check(sim::kHbGreen.rgba() == 0x19CC33FFu && sim::kHbGreenOutline.rgba() == 0x4DFF66FFu,
              "hitborders: interactable palette is #19CC33 / #4DFF66");
        check(sim::kHbWhite.rgba() == 0xFFFFFFFFu, "hitborders: white is #FFFFFF");

        // Full projection of the synthetic world + macro.
        sim::World w = sim::makeFlatTestWorld(4000.0, true);
        sim::MacroSequence m = sim::makeTestMacro(w, 0, 1);
        sim::ReplayResult base = sim::replayMacro(w, m);
        std::vector<sim::Vec2> traj;
        for (const auto& t : base.trajectory) traj.push_back(sim::Vec2{t.x, t.y});
        std::vector<sim::ClickNode> clicks;
        for (size_t i = 0; i < m.events.size(); ++i) {
            sim::ClickNode c;
            c.x = traj[std::min(traj.size() - 1, static_cast<size_t>(m.events[i].step))].x;
            c.y = traj[std::min(traj.size() - 1, static_cast<size_t>(m.events[i].step))].y;
            clicks.push_back(c);
        }
        sim::PlayerState ps = base.snapshots.empty() ? sim::PlayerState{} : base.snapshots.front().game.p1.s;
        ps.x = base.finalX;
        ps.y = base.finalY;

        sim::HitborderProjection proj =
            sim::buildHitborderProjection(w, &ps, &traj, &clicks);
        check(proj.stats.total == static_cast<uint32_t>(proj.shapes.size()) &&
              proj.stats.total > 0,
              "hitborders: projection stats match shape list");
        check(proj.stats.red > 0 && proj.stats.blue > 0 && proj.stats.green > 0 &&
              proj.stats.white > 0,
              "hitborders: all four colours present on the test world");
        check(proj.maxX > proj.minX && proj.maxY > proj.minY,
              "hitborders: projection has finite world bounds");

        bool finite = true;
        for (const auto& d : proj.shapes) {
            if (!std::isfinite(d.cx) || !std::isfinite(d.cy)) finite = false;
            for (uint8_t k = 0; k < d.pointCount; ++k) {
                if (!std::isfinite(d.points[k * 2]) || !std::isfinite(d.points[k * 2 + 1])) {
                    finite = false;
                }
            }
        }
        check(finite, "hitborders: every vertex is finite");

        bool coloursValid = true;
        for (const auto& d : proj.shapes) {
            if (static_cast<uint8_t>(d.cls) > 3) coloursValid = false;
        }
        check(coloursValid, "hitborders: shapes carry a valid 4-colour class");

        sim::HitborderOptions noLedges;
        noLedges.includeSnapLedges = false;
        sim::HitborderProjection projNo =
            sim::buildHitborderProjection(w, nullptr, nullptr, nullptr, noLedges);
        check(projNo.stats.total < proj.stats.total,
              "hitborders: snap-ledges + player/nodes add shapes");

        const std::string csv = sim::hitborderProjectionToCsv(proj);
        const std::string js = sim::hitborderProjectionToJson(proj);
        check(csv.rfind("class,shape", 0) == 0 && js.find("\"stats\"") != std::string::npos,
              "hitborders: CSV + JSON exports serialize");
    }

    // -----------------------------------------------------------------
    section("12. Offscreen video frame compositing");
    {
        // The renderer composites 1280x720 review frames offscreen (float RGBA,
        // no GPU) and checks the four palette colours land where expected.
        fwa::vid::VideoRenderer r;
        fwa::vid::RenderConfig cfg;
        cfg.resolution = fwa::vid::Resolution::HD1080;
        cfg.fps = fwa::vid::FrameRate::Fps60;
        cfg.mode = fwa::vid::HitbordersMode::OverlayOnGameplay;
        cfg.dimOpacity = 0.35f;
        fwa::vid::finalizeConfig(cfg, 2.0);
        cfg.mode = fwa::vid::HitbordersMode::OverlayOnGameplay;
        // Review frames render at 1280x720 regardless of delivery resolution.
        cfg.width = 1280;
        cfg.height = 720;

        check(r.configure(cfg), "video: 1280x720@60 configures");
        check(r.frameWidth() == 1280 && r.frameHeight() == 720,
              "video: frame buffer dimensions match config");

        fwa::vid::FrameStats fs = r.renderSyntheticTestFrame(3);
        check(fs.pixelsWritten == 1280ULL * 720ULL,
              "video: every pixel of the frame is written");
        check(fs.redPixels > 0 && fs.bluePixels > 0 && fs.greenPixels > 0 && fs.whitePixels > 0,
              "video: composite frame contains all four palette colours");
        check(std::abs(fs.meanAlpha - 1.0f) < 1e-6f, "video: opaque final frame");

        // Dim slider: 0% and 100% background dim change the composited frame.
        fwa::vid::RenderScene scene = fwa::vid::makeSyntheticShowcaseScene();
        fwa::vid::RenderConfig dim0 = cfg;
        dim0.dimOpacity = 0.0f;
        fwa::vid::RenderConfig dim1 = cfg;
        dim1.dimOpacity = 1.0f;
        r.configure(dim0);
        const std::vector<uint8_t>& fa = r.renderFrame(scene, 0.0);
        uint64_t sumA = 0;
        for (size_t i = 0; i < fa.size(); i += 4) sumA += fa[i] + fa[i + 1] + fa[i + 2];
        r.configure(dim1);
        const std::vector<uint8_t>& fb2 = r.renderFrame(scene, 0.0);
        uint64_t sumB = 0;
        for (size_t i = 0; i < fb2.size(); i += 4) sumB += fb2[i] + fb2[i + 1] + fb2[i + 2];
        check(sumA != sumB,
              "video: hitborders opacity slider changes the background");

        // Hitborders "Full Showcase" ordering: intro -> gameplay+HUD -> replay.
        fwa::vid::RenderConfig showcase;
        showcase.resolution = fwa::vid::Resolution::UHD4K;
        showcase.fps = fwa::vid::FrameRate::Fps120;
        showcase.mode = fwa::vid::HitbordersMode::FullShowcase;
        check(fwa::vid::finalizeConfig(showcase, 20.0),
              "video: 4K/120 showcase config finalises");
        check(showcase.width == 3840 && showcase.height == 2160 && showcase.frameRate == 120,
              "video: 4K at 120 FPS resolves to 3840x2160@120");
        check(fwa::vid::introEndSeconds(showcase) == 4.5,
              "video: intro spec card runs 0.0-4.5 s");
        fwa::vid::HitbordersSegment seg = fwa::vid::hitbordersSegmentAt(showcase, 1.0);
        check(seg == fwa::vid::HitbordersSegment::Intro,
              "video: t=1.0 s is inside the intro card");
        seg = fwa::vid::hitbordersSegmentAt(showcase, 10.0);
        check(seg == fwa::vid::HitbordersSegment::GameplayHud,
              "video: t=10.0 s is gameplay + HUD");
        seg = fwa::vid::hitbordersSegmentAt(showcase, showcase.totalSeconds - 0.5);
        check(seg == fwa::vid::HitbordersSegment::HitbordersReplay,
              "video: the tail is the hitborders projection replay");
    }

    // -----------------------------------------------------------------
    section("13. TPS & search rate");
    {
        // ---- Rate helpers -------------------------------------------------
        check(sim::tps::stepScaleFor(240.0) == 1.0, "tps: 240 TPS step scale is 1.0");
        check(std::abs(sim::tps::stepScaleFor(6000.0) - 0.04) < 1e-12,
              "tps: 6000 TPS step scale is 0.04");
        check(std::abs(sim::tps::msPerStep(6000.0) - 1.0 / 6.0) < 1e-12,
              "tps: 6000 TPS is 0.1667 ms/step");
        check(std::abs(sim::tps::ticksToMs(6000.0, 6000.0) - 1000.0) < 1e-9,
              "tps: 6000 steps at 6000 TPS is exactly 1 s");
        check(std::abs(sim::tps::to240Frames(6000.0, 6000.0) - 240.0) < 1e-9,
              "tps: 6000 steps at 6000 TPS is 240 stock frames");
        check(std::abs(sim::tps::from240Frames(240.0, 6000.0) - 6000.0) < 1e-9,
              "tps: 240 stock frames is 6000 steps at 6000 TPS");
        check(sim::tps::clampTps(1.0) == sim::tps::kMinTps &&
              sim::tps::clampTps(1e9) == sim::tps::kMaxTps &&
              sim::tps::clampTps(-5.0) == sim::tps::kNativeTps,
              "tps: out-of-range rates clamp to [60, 24000]");

        // ---- Macro rescaling ---------------------------------------------
        sim::World w = sim::makeFlatTestWorld(4000.0, false);
        sim::MacroSequence m240 = sim::makeTestMacro(w, 0, 1);
        check(m240.macroTps == 240.0 && m240.nativeStepMapping,
              "tps: stock macro is tagged 240 TPS native");

        sim::MacroSequence m6k = m240;
        m6k.rescaleToTps(6000.0);
        check(m6k.macroTps == 6000.0 && !m6k.nativeStepMapping,
              "tps: rescale retags the macro to 6000 TPS");
        check(m6k.events.size() == m240.events.size(),
              "tps: rescale preserves the event count");
        check(std::abs(m6k.durationSeconds() - m240.durationSeconds()) < 1e-9,
              "tps: rescale preserves the real-time duration");

        double maxTimeErr = 0.0;
        int maxStepErr = 0;
        for (size_t i = 0; i < m240.events.size() && i < m6k.events.size(); ++i) {
            maxTimeErr = std::max(maxTimeErr,
                                  std::abs(m240.events[i].timestampSec -
                                           m6k.events[i].timestampSec));
            maxStepErr = std::max(maxStepErr,
                                  std::abs(static_cast<int>(m240.events[i].step) -
                                           static_cast<int>(m6k.events[i].step)));
        }
        check(maxTimeErr < 1e-12, "tps: rescale preserves timestamps to 1e-12 s");
        check(maxStepErr > 0, "tps: rescale actually remaps the step indices");

        // Round trip 240 -> 6000 -> 240 is lossless.
        sim::MacroSequence back = m6k;
        back.quantizeTo240();
        check(back.macroTps == 240.0, "tps: quantize returns to 240 TPS");
        bool roundTripOk = true;
        for (size_t i = 0; i < m240.events.size() && i < back.events.size(); ++i) {
            if (std::abs(m240.events[i].timestampSec - back.events[i].timestampSec) > 1e-9) {
                roundTripOk = false;
            }
            if (m240.events[i].step != back.events[i].step) roundTripOk = false;
            if (m240.events[i].down != back.events[i].down) roundTripOk = false;
        }
        check(roundTripOk, "tps: 240 -> 6000 -> 240 round-trip is lossless");

        // Raw reinterpretation keeps the indices.
        sim::MacroSequence raw = m240;
        raw.reinterpretAtTps(1000.0);
        check(raw.macroTps == 1000.0 &&
              raw.events[0].step == m240.events[0].step &&
              raw.nativeStepMapping,
              "tps: raw step mapping keeps indices and only changes the rate");

        // ---- Replay equivalence: 240 vs 6000 -----------------------------
        sim::ReplayOptions ro;
        sim::ReplayResult r240 = sim::replayMacro(w, m240, ro);
        sim::ReplayResult r6k = sim::replayMacro(w, m6k, ro);
        check(r240.completed && r6k.completed,
              "tps: the macro completes at both 240 and 6000 TPS");
        check(r6k.finalTick == r240.finalTick * 25,
              "tps: 6000 TPS replay runs exactly 25x the steps of 240 TPS");
        check(std::abs(r6k.finalX - r240.finalX) < 1e-6 &&
              std::abs(r6k.finalY - r240.finalY) < 1e-6,
              "tps: 6000 TPS replay lands in the same world position");
        check(std::abs(static_cast<double>(r6k.finalTick) / 6000.0 -
                       static_cast<double>(r240.finalTick) / 240.0) < 1e-9,
              "tps: 6000 TPS replay takes the same real time");

        // Force-240 replay of a 6000 TPS macro (quantized path).
        sim::ReplayOptions qopts;
        qopts.tpsMode = sim::ReplayTpsMode::Force240;
        sim::MacroSequence m6q = m6k;
        m6q.quantizeTo240();
        sim::ReplayResult rq = sim::replayMacro(w, m6q, qopts);
        check(rq.completed && rq.finalTick == r240.finalTick,
              "tps: quantized 240 Hz replay matches the native run");

        // ---- Window counting at 6000 TPS ---------------------------------
        sim::MacroSequence m6c = m240;
        m6c.rescaleToTps(6000.0);
        sim::WindowCountOptions o6;
        o6.maxWindowSweep = 30;
        o6.cbfSubdivisions = 4;
        o6.includeDependentPairs = false;
        o6.threadCount = 4;
        sim::WindowCountReport rep6 = sim::countFrameWindows(w, m6c, o6);
        check(rep6.macroCompleted && rep6.macroTps == 6000.0,
              "tps: window count runs at 6000 TPS");
        check(rep6.sweepTicks == 750,
              "tps: +-30 tick sweep at 240 scales to +-750 steps at 6000");
        check(!rep6.inputs.empty() && rep6.inputs[0].macroTps == 6000.0,
              "tps: per-input results carry the 6000 TPS rate");

        if (!rep6.inputs.empty()) {
            const sim::InputWindowResult& in = rep6.inputs[0];
            // widthMs = widthTicks / tps * 1000, equiv240 = widthTicks * 240/tps
            const double expectMs = static_cast<double>(in.frameWindowWidth) / 6000.0 * 1000.0;
            const double expectEq = static_cast<double>(in.frameWindowWidth) * (240.0 / 6000.0);
            check(std::abs(in.widthMs - expectMs) < 1e-9,
                  "tps: widthMs uses macroTps, not the 240 Hz constant");
            check(std::abs(in.equiv240HzFrames - expectEq) < 1e-9,
                  "tps: equiv240HzFrames converts 6000 TPS steps to stock frames");
            check(std::abs(in.equiv240HzFrames - in.frameWindowWidth / 25.0) < 1e-9,
                  "tps: 6000 TPS steps / 25 == 240 Hz frames");
        }

        // Same macro counted at 240 Hz. The two physics resolutions do not
        // report identical widths: 6000 TPS substeps the integrator, so the
        // cube cannot tunnel through the spike between samples and the
        // window is genuinely wider (verified by independent brute force).
        // What must hold: the finer-resolution window covers the stock-240
        // integer window, and it is measured in 1/6000 s steps.
        sim::WindowCountOptions o240;
        o240.maxWindowSweep = 30;
        o240.cbfSubdivisions = 4;
        o240.includeDependentPairs = false;
        o240.threadCount = 4;
        sim::WindowCountReport rep240 = sim::countFrameWindows(w, m240, o240);
        if (!rep240.inputs.empty() && !rep6.inputs.empty()) {
            const double lo6 = static_cast<double>(rep6.inputs[0].earliestValidStep) / 25.0;
            const double hi6 = static_cast<double>(rep6.inputs[0].latestValidStep) / 25.0;
            check(lo6 <= static_cast<double>(rep240.inputs[0].earliestValidStep) + 1e-9 &&
                  hi6 >= static_cast<double>(rep240.inputs[0].latestValidStep) - 1e-9,
                  "tps: 6000 TPS window covers the 240 Hz window");
            check(rep6.inputs[0].frameWindowWidth > rep240.inputs[0].frameWindowWidth,
                  "tps: 6000 TPS window spans more steps than the 240 Hz window");
            check(rep6.inputs[0].widthMs >= rep240.inputs[0].widthMs,
                  "tps: substepped 6000 TPS window is at least as wide in real time");
        }

        // Quantize path: a 6000 TPS macro counted at 240 Hz.
        sim::WindowCountOptions oq;
        oq.maxWindowSweep = 30;
        oq.cbfSubdivisions = 4;
        oq.includeDependentPairs = false;
        oq.threadCount = 4;
        oq.quantizeTo240 = true;
        sim::WindowCountReport repQ = sim::countFrameWindows(w, m6c, oq);
        check(repQ.macroCompleted && repQ.quantizedTo240 && repQ.macroTps == 240.0,
              "tps: quantize-240 count yields a 240 TPS report");

        // ---- Search at 6000 TPS -------------------------------------------
        sim::SearchOptions s6;
        s6.beamWidth = 8;          // small beam keeps the check fast
        s6.targetTps = 6000.0;
        s6.minHoldMs = 1.0;
        sim::SearchResult sr6 = sim::searchPath(w, s6);
        check(sr6.ok, "tps: pathfinder solves at 6000 TPS");
        if (sr6.ok) {
            check(sr6.macro.macroTps == 6000.0,
                  "tps: a 6000 TPS solve is tagged 6000 TPS");
            check(sr6.ticksSearched >= 240ull * 25ull,
                  "tps: a 6000 TPS solve searches >240 stock-frame-equivalents");
            sim::ReplayOptions vr;
            sim::ReplayResult vrr = sim::replayMacro(w, sr6.macro, vr);
            check(vrr.completed, "tps: the 6000 TPS solution verifies on replay");
            // Real-time length must match a 240 TPS solve of the same level.
            const double solvedReal = static_cast<double>(vrr.finalTick) / 6000.0;
            check(solvedReal > 1.0 && solvedReal < 60.0,
                  "tps: the 6000 TPS solve is a sane real-time length");
        }

        // Hold guard: min-hold scaling.
        check(sim::SearchOptions{}.minHoldTicks() == 1,
              "tps: default 4 ms min hold is 1 step at 240 TPS");
        sim::SearchOptions ms6; ms6.targetTps = 6000.0; ms6.minHoldMs = 4.0;
        check(ms6.minHoldTicks() == 24,
              "tps: 4 ms min hold is 24 steps at 6000 TPS");
        sim::SearchOptions ms240; ms240.targetTps = 240.0; ms240.minHoldMs = 4.0;
        check(ms240.commitWindowTicks() == 2,
              "tps: 8 ms commit window is 2 steps at 240 TPS");

        // ---- Frame accumulator (the engine's step pacing) ------------------
        {
            sim::tps::StepAccumulator acc;
            // 6000 TPS is exactly 25 steps per native frame, every frame.
            bool exact6000 = true;
            for (int f = 0; f < 240; ++f) {
                if (acc.advance(6000.0, 64) != 25u) exact6000 = false;
            }
            check(exact6000 && acc.remainder() == 0.0,
                  "tps: 6000 TPS advances exactly 25 steps per frame");

            // 1000 TPS is 4.1667 steps/frame: 4 on most frames, a 5th every 6th.
            acc.reset();
            uint64_t total = 0;
            for (int f = 0; f < 240; ++f) total += acc.advance(1000.0, 64);
            check(total == 1000ull,
                  "tps: 1000 TPS averages exactly 1000 steps per 240 frames");

            // 360 TPS: 1.5 steps/frame -> alternates 1,2,1,2 ... (the 0.5
            // remainder carries into the next frame).
            acc.reset();
            std::vector<uint32_t> perFrame;
            perFrame.reserve(4);
            for (int f = 0; f < 4; ++f) perFrame.push_back(acc.advance(360.0, 64));
            check(perFrame[0] == 1u && perFrame[1] == 2u && perFrame[2] == 1u &&
                  perFrame[3] == 2u,
                  "tps: 360 TPS alternates 1/2 steps per frame");
            bool onlyOneOrTwo = true;
            for (uint32_t v : perFrame) {
                if (v != 1u && v != 2u) onlyOneOrTwo = false;
            }
            check(onlyOneOrTwo, "tps: 360 TPS never advances more than 2 steps per frame");

            // The cap is honoured and never returns zero.
            acc.reset();
            check(acc.advance(24000.0, 32) == 32u,
                  "tps: maxStepsPerFrame clamps a 24000 TPS frame to 32 steps");
            acc.reset();
            check(acc.advance(60.0, 64) == 1u,
                  "tps: 60 TPS still advances at least one step per frame");

            // One second of frames must equal the rate, for every preset.
            for (uint32_t i = 0; i < sim::tps::kPresetCount; ++i) {
                const double rate = sim::tps::kPresetRates[i];
                sim::tps::StepAccumulator a;
                uint64_t sum = 0;
                for (int f = 0; f < 240; ++f) sum += a.advance(rate, 1024);
                char buf[128];
                std::snprintf(buf, sizeof(buf),
                              "tps: %.0f TPS averages exactly %.0f steps/s", rate, rate);
                check(static_cast<double>(sum) == rate, buf);
            }
        }

        // ---- NaN Precision must convert widths at the count's own rate ------
        {
            sim::NanPrecisionParams np;
            sim::NanPrecisionResult nr240 = sim::computeNanPrecision(rep240, np);
            sim::NanPrecisionResult nr6k = sim::computeNanPrecision(rep6, np);
            check(!nr6k.inputs.empty() && nr6k.inputs[0].macroTps == 6000.0,
                  "tps: NaN precision carries the 6000 TPS rate");
            if (!nr6k.inputs.empty() && !nr240.inputs.empty()) {
                const double nanWidthMs6 = nr6k.inputs[0].widthMs;
                const double nanWidthMs240 = nr240.inputs[0].widthMs;
                // Same substepping effect as the counter: the 6000 TPS
                // window is wider in real time, but it must be measured at
                // the 6000 TPS rate (see the stale-constant check below).
                check(nanWidthMs6 >= nanWidthMs240,
                      "tps: NaN width at 6000 TPS covers the 240 Hz width");
                // NaN uses the physical window = max(frame span, CBF span), so
                // it must match the counter's CBF width when CBF is wider.
                const double expectMs = std::max(
                    static_cast<double>(rep6.inputs[0].frameWindowWidth),
                    rep6.inputs[0].cbfWidthTicks) / 6000.0 * 1000.0;
                check(std::abs(nanWidthMs6 - expectMs) < 1e-9,
                      "tps: NaN width matches the counter's physical CBF window");
                // A fixed 240 Hz constant would have inflated this 25x.
                check(nanWidthMs6 < nanWidthMs240 * 2.0,
                      "tps: NaN does not apply a stale 240 Hz constant");
            }
            // Tier boundaries are 240 Hz frames: every input must land in a
            // tier at least as lenient as its 240 Hz counterpart once the
            // widths are converted at the count's own rate.
            bool tiersOk = nr6k.inputs.size() == nr240.inputs.size() &&
                           !nr6k.inputs.empty();
            for (size_t i = 0; tiersOk && i < nr6k.inputs.size(); ++i) {
                tiersOk = nr6k.inputs[i].tier >= nr240.inputs[i].tier;
            }
            check(tiersOk,
                  "tps: 240 Hz-equivalent tiering keeps lenient inputs lenient");
        }

        // ---- Report serialization ----------------------------------------
        const std::string j6 = sim::reportToJson(rep6);
        check(j6.find("\"macroTps\": 6000") != std::string::npos &&
              j6.find("\"widthMs\"") != std::string::npos,
              "tps: JSON report exposes macroTps + widthMs");
        const std::string c6 = sim::reportToCsv(rep6);
        check(c6.find("widthMs") != std::string::npos,
              "tps: CSV report exposes the TPS-aware columns");
    }

    // -----------------------------------------------------------------
    section("14. CLI surface");
    {
        check(std::string(FWA_VERSION_STRING) == "1.0.0", "version macro consistent");
    }

    std::printf("\n==========================================================\n");
    std::printf(" %d checks, %d failures -> %s\n", g_checks, g_failures,
                g_failures == 0 ? "ALL OK" : "FAILED");
    std::printf("==========================================================\n");
    return g_failures == 0 ? 0 : 1;
}


// ---------------------------------------------------------------------------
// nan
// ---------------------------------------------------------------------------
int cmdNan(int argc, char** argv) {
    std::string macroPath;
    double sigma = 6.5;
    double target = 86400.0;
    bool tieredJson = false;
    std::string presetKey = "nan";

    double macroTpsOpt = 0.0;
    for (int i = 0; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--sigma" && i + 1 < argc) sigma = std::atof(argv[++i]);
        else if (a == "--target" && i + 1 < argc) target = std::atof(argv[++i]);
        else if (a == "--preset" && i + 1 < argc) presetKey = argv[++i];
        else if (a == "--macro-tps" && i + 1 < argc) macroTpsOpt = std::atof(argv[++i]);
        else if (a == "--rescale-tps" && i + 1 < argc) macroTpsOpt = std::atof(argv[++i]);
        else if (a == "--tiered-json") tieredJson = true;
        else if (!a.empty() && a[0] != '-') macroPath = a;
    }

    sim::World world = sim::makeFlatTestWorld(4000.0, false);
    sim::MacroSequence macro;
    if (!macroPath.empty()) {
        sim::MacroLoadResult load = sim::loadMacroFromFile(macroPath);
        if (!load.ok) { std::printf("error: %s\n", load.error.c_str()); return 1; }
        macro = load.macro;
    } else {
        macro = sim::makeTestMacro(world, 0, 1);
    }

    if (macroTpsOpt > 0.0) macro.rescaleToTps(macroTpsOpt);

    sim::WindowCountOptions opts;
    sim::applyCountingPreset(sim::countingPresetFromKey(presetKey), opts);
    if (macroTpsOpt > 0.0) opts.replayTps = macroTpsOpt;
    sim::WindowCountReport rep = sim::countFrameWindows(world, macro, opts);

    sim::NanPrecisionParams np;
    np.sigma0Ms = sigma;
    np.targetCompletionSec = target;
    np.label = rep.presetName;
    sim::NanPrecisionResult nr = sim::computeNanPrecision(rep, np);

    std::printf("\n--- NaN Precision ---------------------------------------\n");
    std::printf("Preset            : %s\n", rep.presetName.c_str());
    std::printf("Macro TPS         : %.0f (window ms use this rate)\n", rep.macroTps);
    std::printf("Inputs            : %u  (pairs: %u)\n", nr.totalInputs, nr.totalPairs);
    std::printf("Raw precision     : %.2f sigma/s  (sigma0 = %.4f ms)\n",
                nr.rawPrecisionSigmaPerSec, nr.rawSigma0Ms);
    std::printf("Nerve inflated    : %.2f sigma/s  (sigma0 = %.4f ms)\n",
                nr.nerveInflatedSigmaPerSec, nr.nerveSigma0Ms);
    std::printf("P(clear) @%.2fms  : %.6g\n", sigma, nr.pClear);
    std::printf("E[T] @%.2fms      : %.4g s\n", sigma, nr.expectedCompletionSec);
    std::printf("E[T] @solved      : %.4g s  (target %.0f s, %s)\n",
                nr.solvedExpectedCompletionSec, nr.targetCompletionSec,
                nr.solved ? "converged" : "bracketed");
    if (!nr.pairs.empty()) {
        std::printf("Pair joint gain   : %.3f\n", nr.pairJointGain);
    }

    std::printf("\n%-8s %-46s %6s %6s %8s\n", "tier", "label", "inputs", "clicks", "frac");
    for (uint32_t i = 0; i < sim::kNanTierCount; ++i) {
        const sim::NanTierSummary& t = nr.tiers[i];
        if (t.inputs == 0) continue;
        std::printf("%-8s %-46s %6u %6u %7.1f%%\n",
                    sim::nanTier(i).sidebarLabel, sim::nanTier(i).legendLabel,
                    t.inputs, t.expectedClicks, t.fraction * 100.0);
    }

    if (tieredJson) std::printf("\n%s\n", sim::nanPrecisionToJson(nr).c_str());
    return 0;
}

// ---------------------------------------------------------------------------
// hitborders
// ---------------------------------------------------------------------------
int cmdHitborders(int argc, char** argv) {
    std::string macroPath, csvOut, jsonOut;
    for (int i = 0; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--macro" && i + 1 < argc) macroPath = argv[++i];
        else if (a == "--csv" && i + 1 < argc) csvOut = argv[++i];
        else if (a == "--json" && i + 1 < argc) jsonOut = argv[++i];
    }

    sim::World world = sim::makeFlatTestWorld(4000.0, true);

    sim::PlayerState player;
    std::vector<sim::Vec2> trajectory;
    std::vector<sim::ClickNode> clicks;

    sim::MacroSequence macro;
    if (!macroPath.empty()) {
        sim::MacroLoadResult load = sim::loadMacroFromFile(macroPath);
        if (!load.ok) { std::printf("error: %s\n", load.error.c_str()); return 1; }
        macro = load.macro;
    } else {
        macro = sim::makeTestMacro(world, 0, 1);
    }

    sim::ReplayOptions ro;
    ro.recordTrajectory = true;
    sim::ReplayResult base = sim::replayMacro(world, macro, ro);
    player.x = base.finalX;
    player.y = base.finalY;
    trajectory.reserve(base.trajectory.size());
    for (const sim::TrajectorySample& t : base.trajectory) {
        trajectory.push_back(sim::Vec2{t.x, t.y});
    }
    // Click nodes sit at the player position on the event's tick.
    for (const sim::MacroEvent& e : macro.events) {
        sim::ClickNode c;
        c.down = e.down;
        c.widthMs = 0.0;
        if (e.step < base.trajectory.size()) {
            c.x = base.trajectory[e.step].x;
            c.y = base.trajectory[e.step].y;
        } else if (!trajectory.empty()) {
            c.x = trajectory.back().x;
            c.y = trajectory.back().y;
        }
        clicks.push_back(c);
    }

    sim::HitborderOptions hopts;
    sim::HitborderProjection proj =
        sim::buildHitborderProjection(world, &player, &trajectory, &clicks, hopts);

    std::printf("\n--- Hitborders Projection -------------------------------\n");
    std::printf("Shapes            : %u (white %u, red %u, blue %u, green %u)\n",
                proj.stats.total, proj.stats.white, proj.stats.red,
                proj.stats.blue, proj.stats.green);
    std::printf("World bounds      : x [%.1f, %.1f]  y [%.1f, %.1f]\n",
                proj.minX, proj.maxX, proj.minY, proj.maxY);
    std::printf("Macro             : %zu events, %zu trajectory samples\n",
                macro.events.size(), trajectory.size());

    if (!csvOut.empty()) {
        check(writeFile(csvOut, sim::hitborderProjectionToCsv(proj)),
              ("wrote " + csvOut).c_str());
    }
    if (!jsonOut.empty()) {
        check(writeFile(jsonOut, sim::hitborderProjectionToJson(proj)),
              ("wrote " + jsonOut).c_str());
    }
    if (g_failures > 0) { g_failures = 0; g_checks = 0; return 1; }
    g_checks = 0;
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        usage();
        return 1;
    }

    const std::string cmd = argv[1];

    if (cmd == "--version" || cmd == "-v") {
        std::printf("fwacli v%s\n", FWA_VERSION_STRING);
        return 0;
    }
    if (cmd == "--self-test") {
        return cmdSelfTest();
    }
    if (cmd == "-h" || cmd == "--help" || cmd == "help") {
        usage();
        return 0;
    }
    if (cmd == "count")   return cmdCount(argc - 2, argv + 2);
    if (cmd == "solve")   return cmdSolve(argc - 2, argv + 2);
    if (cmd == "convert") return cmdConvert(argc - 2, argv + 2);
    if (cmd == "verify")  return cmdVerify(argc - 2, argv + 2);
    if (cmd == "bench")   return cmdBench(argc - 2, argv + 2);
    if (cmd == "nan")     return cmdNan(argc - 2, argv + 2);
    if (cmd == "hitborders") return cmdHitborders(argc - 2, argv + 2);

    std::printf("unknown command: %s\n\n", cmd.c_str());
    usage();
    return 1;
}
