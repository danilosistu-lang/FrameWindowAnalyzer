#include "sim/synthetic.hpp"
#include "sim/object_ids.hpp"

#include <cmath>
#include <cstring>
#include <sstream>

namespace sim {

namespace {

ObjectDef makeBlock(double x, double y, double w, double h) {
    ObjectDef o;
    o.id = ids::kBlockDefault;
    o.kind = ObjectKind::Solid;
    o.x = static_cast<float>(x);
    o.y = static_cast<float>(y);
    o.w = static_cast<float>(w);
    o.h = static_cast<float>(h);
    return o;
}

ObjectDef makeSpike(double x, double y) {
    ObjectDef o;
    o.id = ids::kSpike;
    o.kind = ObjectKind::Hazard;
    o.x = static_cast<float>(x);
    o.y = static_cast<float>(y);
    o.w = 30.0f;
    o.h = 30.0f;
    o.hazardShape = 0;
    return o;
}

} // namespace

World makeFlatTestWorld(double length, bool withCbfSection) {
    World w;
    w.header.levelLength = length;
    w.header.startX = 0.0;
    w.header.startY = 15.0;
    w.header.startMode = static_cast<uint8_t>(Gamemode::Cube);
    w.header.startSpeed = 1;

    // Floor: 4 long slabs of height 60 starting below y=0.
    for (double x = 0.0; x < length; x += 1000.0) {
        w.objects.push_back(makeBlock(x + 500.0, -30.0, 1000.0, 60.0));
    }

    // Spike clusters the macro must jump over.
    w.objects.push_back(makeSpike(600.0, 15.0));
    w.objects.push_back(makeSpike(1150.0, 15.0));
    w.objects.push_back(makeSpike(1700.0, 15.0));
    w.objects.push_back(makeSpike(2250.0, 15.0));
    w.objects.push_back(makeSpike(2800.0, 15.0));

    // A low ceiling block that clips an over-jump early.
    w.objects.push_back(makeBlock(880.0, 140.0, 260.0, 40.0));

    if (withCbfSection) {
        // Narrow wave corridor: 220 wide with 46-unit clearances. The wave
        // survival depends on the exact sub-step alpha of the entry edge.
        for (int i = 0; i < 6; ++i) {
            w.objects.push_back(makeBlock(3300.0 + i * 120.0, 180.0, 40.0, 120.0));
            w.objects.push_back(makeBlock(3300.0 + i * 120.0, -40.0, 40.0, 120.0));
        }
        ObjectDef portal;
        portal.id = ids::kPortalWave;
        portal.kind = ObjectKind::Portal;
        portal.portalType = static_cast<uint8_t>(PortalType::Mode);
        portal.modeNew = static_cast<uint8_t>(Gamemode::Wave);
        portal.x = 3150.0f;
        portal.y = 60.0f;
        portal.w = 30.0f;
        portal.h = 30.0f;
        w.objects.push_back(portal);
    }

    w.buildSpatialIndex();
    w.buildGroupIndex();
    return w;
}

MacroSequence makeTestMacro(const World& world, int32_t jitter, uint32_t seed) {
    (void)world;
    MacroSequence m;
    m.name = "synthetic-test";
    m.sourceFormat = MacroFormat::GDR;
    m.sourceFps = 240.0;

    Lcg rng;
    rng.seed(seed ? seed : 1u);

    // Jump presses tuned against makeFlatTestWorld: the cube clears each spike
    // with a ~12 tick hold at 1.0x speed (5.193 units/tick).
    const uint64_t jumpTicks[5] = {449, 872, 1296, 1720, 2143};
    const uint64_t holdTicks[5] = {12, 12, 12, 12, 12};

    int64_t lastTick = -1;
    for (int i = 0; i < 5; ++i) {
        int64_t off = 0;
        if (jitter > 0) {
            off = static_cast<int64_t>(rng.next15() % (2 * jitter + 1)) - jitter;
        }
        int64_t pressTick = static_cast<int64_t>(jumpTicks[i]) + off;
        if (pressTick <= lastTick) pressTick = lastTick + 1;
        if (pressTick < 0) continue;

        MacroEvent e1;
        e1.step = static_cast<uint64_t>(pressTick);
        e1.down = true;
        e1.timestampSec = static_cast<double>(e1.step) / 240.0;
        m.events.push_back(e1);

        MacroEvent e2;
        e2.step = static_cast<uint64_t>(pressTick) + holdTicks[i];
        e2.down = false;
        e2.timestampSec = static_cast<double>(e2.step) / 240.0;
        m.events.push_back(e2);

        lastTick = static_cast<int64_t>(e2.step);
    }
    return m;
}

// ---------------------------------------------------------------------------
// Test encoders for all 8 formats (mirrors the parsers' expected layout).
// ---------------------------------------------------------------------------
std::vector<uint8_t> encodeMacroForTest(const MacroSequence& macro, int formatIndex) {
    std::vector<uint8_t> out;
    std::ostringstream json;

    const double fps = 240.0;
    auto frameOf = [&](const MacroEvent& e) {
        return static_cast<double>(e.step) * (fps / 240.0) + e.subStepOffset;
    };

    auto put = [&](const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        out.insert(out.end(), b, b + n);
    };
    auto putU32 = [&](uint32_t v) { put(&v, 4); };
    auto putF32 = [&](float v) { put(&v, 4); };
    auto putF64 = [&](double v) { put(&v, 8); };

    switch (formatIndex) {
        case 1: { // GDR JSON
            json << "{\"framerate\":240,\"seed\":" << macro.seed
                 << ",\"author\":\"selftest\",\"description\":\"roundtrip\",\"inputs\":[";
            for (size_t i = 0; i < macro.events.size(); ++i) {
                const MacroEvent& e = macro.events[i];
                if (i) json << ',';
                json << "{\"frame\":" << e.step << ",\"down\":" << (e.down ? "true" : "false")
                     << ",\"2p\":" << (e.player2 ? "true" : "false")
                     << ",\"subframe\":" << e.subStepOffset << '}';
            }
            json << "]}";
            const std::string s = json.str();
            out.assign(s.begin(), s.end());
            return out;
        }
        case 2: { // Silicate binary (SLCT)
            put("SLCT", 4);
            putF64(240.0);
            putU32(static_cast<uint32_t>(macro.events.size()));
            for (const MacroEvent& e : macro.events) {
                putF64(frameOf(e));
                uint8_t state = static_cast<uint8_t>((e.down ? 1u : 0u) | (e.player2 ? 2u : 0u));
                put(&state, 1);
            }
            return out;
        }
        case 3: { // xdBot JSON
            json << "{\"fps\":240,\"name\":\"roundtrip\",\"macro\":[";
            for (size_t i = 0; i < macro.events.size(); ++i) {
                const MacroEvent& e = macro.events[i];
                if (i) json << ',';
                json << "{\"frame\":" << e.step << ",\"down\":" << (e.down ? "true" : "false")
                     << ",\"player2\":" << (e.player2 ? "true" : "false") << '}';
            }
            json << "]}";
            const std::string s = json.str();
            out.assign(s.begin(), s.end());
            return out;
        }
        case 4: { // ReplayEngine binary (RE)
            put("RE", 2);
            putF32(240.0f);
            putU32(static_cast<uint32_t>(macro.events.size()));
            for (const MacroEvent& e : macro.events) {
                putU32(static_cast<uint32_t>(e.step));
                uint8_t state = e.down ? 1u : 0u;
                uint8_t p2 = e.player2 ? 1u : 0u;
                put(&state, 1);
                put(&p2, 1);
            }
            return out;
        }
        case 5: { // Mega Hack JSON
            json << "{\"meta\":{\"fps\":240,\"seed\":" << macro.seed << "},\"events\":[";
            for (size_t i = 0; i < macro.events.size(); ++i) {
                const MacroEvent& e = macro.events[i];
                if (i) json << ',';
                json << "{\"frame\":" << e.step << ",\"down\":" << (e.down ? "true" : "false")
                     << ",\"p2\":" << (e.player2 ? "true" : "false") << '}';
            }
            json << "]}";
            const std::string s = json.str();
            out.assign(s.begin(), s.end());
            return out;
        }
        case 6: { // Echo binary (ECHO)
            put("ECHO", 4);
            putU32(macro.seed);
            putF64(240.0);
            putU32(static_cast<uint32_t>(macro.events.size()));
            for (const MacroEvent& e : macro.events) {
                putU32(static_cast<uint32_t>(e.step));
                uint8_t state = static_cast<uint8_t>((e.down ? 1u : 0u) | (e.player2 ? 2u : 0u));
                put(&state, 1);
            }
            return out;
        }
        case 7: { // zBot binary (ZBF)
            const float delta = 1.0f / 240.0f;
            put(&delta, 4);
            const float speedhack = 1.0f;
            put(&speedhack, 4);
            for (const MacroEvent& e : macro.events) {
                putU32(static_cast<uint32_t>(e.step));
                uint8_t state = static_cast<uint8_t>((e.down ? 1u : 0u) | (e.player2 ? 2u : 0u));
                put(&state, 1);
            }
            return out;
        }
        case 8: { // TASBot text
            std::ostringstream txt;
            for (const MacroEvent& e : macro.events) {
                txt << e.step << ' ' << (e.down ? "click" : "release") << ' '
                    << (e.player2 ? "p2" : "p1") << '\n';
            }
            const std::string s = txt.str();
            out.assign(s.begin(), s.end());
            return out;
        }
        default:
            return out;
    }
}

} // namespace sim
