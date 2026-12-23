#include "world_export.hpp"
#include "offsets.hpp"
#include "sim/object_ids.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <vector>

// cocos2d::ZipUtils (already included via <Geode/Geode.hpp> -> cocos2d.h, but
// named explicitly so this file does not depend on umbrella ordering).
#include <Geode/cocos/support/zip_support/ZipUtils.h>

namespace fwa {

namespace {

// k4 decoding: base64 -> zlib inflate -> URL-decode.
//
// This deliberately does NOT call zlib directly. The mod is a DLL: it only sees
// the import libraries Geode links to it (libcocos2d, libExtensions, fmod,
// ...), and zlib is statically baked into libcocos2d rather than exported, so
// uncompress()/inflate() fail at link time with LNK2019.
//
// cocos2d::ZipUtils does exactly this job and IS exported from libcocos2d:
//   decompressString(bytes, encrypt=false, key=0)  -> the zlib inflate
//   urlDecode(str)                                 -> the %XX decode
// On Windows `gd::string` is a plain `std::string` typedef, so these pass
// straight through.
std::string decodeK4(const std::string& encoded) {
    // 1. base64 -> binary. GD's URL-safe decoder also undoes the character
    //    remap that GD's encoder applies.
    std::string binary = cocos2d::ZipUtils::base64URLDecode(encoded);
    if (binary.empty()) return {};

    // 2. zlib inflate. encrypt=false means no XOR pass, so the key is inert.
    const std::string inflated =
        cocos2d::ZipUtils::decompressString(binary, false, 0);
    if (inflated.empty()) return {};

    // 3. percent-decode. Only applied when the payload actually contains an
    //    escape: GD's own urlDecode also rewrites '+' to ' ', which would
    //    corrupt object strings that legitimately contain a plus.
    if (inflated.find('%') != std::string::npos) {
        return cocos2d::ZipUtils::urlDecode(inflated);
    }
    return inflated;
}

// Parse "k,v,k,v,..." property lists, splitting on unescaped commas.
std::vector<std::string> splitKeyValues(const std::string& line) {
    std::vector<std::string> parts;
    std::string cur;
    for (char c : line) {
        if (c == ',') {
            parts.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    parts.push_back(cur);
    return parts;
}

int toInt(const std::string& s, int fallback = 0) {
    int v = fallback;
    std::from_chars(s.data(), s.data() + s.size(), v);
    return v;
}

double toDouble(const std::string& s, double fallback = 0.0) {
    try {
        return std::stod(s);
    } catch (...) {
        return fallback;
    }
}

sim::ObjectKind classify(int id) {
    if (sim::ids::isTrigger(id)) return sim::ObjectKind::Trigger;
    if (sim::ids::isPortal(id)) return sim::ObjectKind::Portal;
    if (sim::ids::isOrb(id)) return sim::ObjectKind::Orb;
    if (sim::ids::isPad(id)) return sim::ObjectKind::Pad;
    if (sim::ids::isHazard(id)) return sim::ObjectKind::Hazard;
    if (sim::ids::isSlope(id)) return sim::ObjectKind::Slope;
    if (id == sim::ids::kEndWall) return sim::ObjectKind::EndWall;
    if (id <= 0) return sim::ObjectKind::Decoration;
    return sim::ObjectKind::Solid;
}

// Convert GD object units: level coordinates are centred at (15,15) per cell.
void applyTriggerProps(sim::TriggerDef& t, const std::vector<std::string>& kv) {
    for (size_t i = 0; i + 1 < kv.size(); i += 2) {
        const std::string& k = kv[i];
        const std::string& v = kv[i + 1];

        if (k == "10") t.rotationDeg = toDouble(v);
        else if (k == "28") t.touchTriggered = toInt(v) != 0;
        else if (k == "51") t.targetGroup = toInt(v);
        else if (k == "71") t.centerGroup = toInt(v);
        else if (k == "23") t.duration = toDouble(v);
        else if (k == "8") t.moveX = toDouble(v);
        else if (k == "9") t.moveY = toDouble(v);
        else if (k == "68") t.rotationDeg = toDouble(v);
        else if (k == "128") t.scaleX = toDouble(v, 1.0);
        else if (k == "129") t.scaleY = toDouble(v, 1.0);
        else if (k == "85") t.alpha = toDouble(v, 1.0);
        else if (k == "30") t.easing = toInt(v);
        else if (k == "7") t.activateGroup = toInt(v) != 0;
        else if (k == "31") t.activateGroup = toInt(v) != 0;
        else if (k == "35") t.itemID = toInt(v);
        else if (k == "36") t.countValue = toInt(v);
        else if (k == "88") t.countValue = toInt(v);
        else if (k == "89") t.itemID = toInt(v);
        else if (k == "90") t.compareOp = toInt(v);
        else if (k == "22") t.followSpeed = toDouble(v, 1.0);
        else if (k == "123") t.maxSpeed = toDouble(v);
        else if (k == "393") t.followDelay = toDouble(v);
        else if (k == "394") t.activateGroup = toInt(v) != 0;
        else if (k == "479") t.spawnDelay = toDouble(v);
        else if (k == "460") t.easing = toInt(v);
        else if (k == "461") t.timeWarp = toDouble(v, 1.0);
        else if (k == "462") t.randomSeed = toInt(v);
        else if (k == "463") t.chancePercent = toDouble(v, 100.0);
        else t.raw += k + "=" + v + ";";
    }
}

} // namespace

bool decodeLevelString(const std::string& encoded, std::string& outHeader, std::string& outObjects) {
    if (encoded.empty()) return false;
    const std::string decoded = decodeK4(encoded);
    if (decoded.empty()) return false;

    const size_t sep = decoded.find(';');
    if (sep == std::string::npos) return false;

    // Decrypted k4 layout is `header;object;object;...;` -- the FIRST
    // semicolon separates the level header (kS38 colours, kA* settings, ...)
    // from the first object, it does NOT separate objects from header.
    // Assigning the halves the other way round fed the header to the object
    // parser: one bogus id=0 object at (15,15), levelLength = 15+300, so the
    // search "completed" in ~12 ticks with action 0 and emitted a 0-event
    // macro (0 inputs, 0.000 s). Objects come from everything after the
    // first ';'.
    outHeader = decoded.substr(0, sep);
    outObjects = decoded.substr(sep + 1);
    return true;
}

sim::World exportWorldFromLevelString(const std::string& levelData, const std::string& headerData) {
    sim::World world;

    // The level-start half is a flat `k,v,k,v,...` sequence (gd.docs
    // inner-level-string table): kA2 = start gamemode, kA3 = mini,
    // kA4 = speed, kA8 = dual, kA11 = flipped gravity, kA13 = song
    // offset. Colours (kS38) and textures are not simulated. The level
    // length is derived from the farthest object below, so an empty or
    // garbled objects half must not turn into a 300-unit "level" (see the
    // guard on levelLength).
    if (!headerData.empty()) {
        const std::vector<std::string> kv = splitKeyValues(headerData);
        for (size_t i = 0; i + 1 < kv.size(); i += 2) {
            const std::string& k = kv[i];
            const std::string& v = kv[i + 1];
            if (k == "kA2") {
                const int mode = toInt(v, -1);
                if (mode >= 0 && mode <= 7) world.header.startMode = static_cast<uint8_t>(mode);
            } else if (k == "kA3") {
                world.header.startMini = toInt(v) != 0;
            } else if (k == "kA4") {
                const int speed = toInt(v, -1);
                if (speed >= 0 && speed <= 4) world.header.startSpeed = static_cast<uint8_t>(speed);
            } else if (k == "kA8") {
                world.header.dualStart = toInt(v) != 0;
            } else if (k == "kA11") {
                world.header.startGravity = toInt(v) != 0;
            } else if (k == "kA13") {
                const double off = toDouble(v, 0.0);
                if (std::isfinite(off)) world.header.songOffset = off;
            }
        }
    }

    double maxX = 0.0;
    size_t lineStart = 0;

    while (lineStart < levelData.size()) {
        size_t lineEnd = levelData.find(';', lineStart);
        if (lineEnd == std::string::npos) lineEnd = levelData.size();
        const std::string line = levelData.substr(lineStart, lineEnd - lineStart);
        lineStart = lineEnd + 1;
        if (line.empty()) continue;

        const std::vector<std::string> kv = splitKeyValues(line);
        if (kv.size() < 2) continue;

        const int id = toInt(kv[1], 0);
        sim::ObjectDef obj;
        obj.id = id;
        obj.kind = classify(id);

        int xGrid = 0, yGrid = 0;
        bool flipX = false, flipY = false;

        for (size_t i = 0; i + 1 < kv.size(); i += 2) {
            const std::string& k = kv[i];
            const std::string& v = kv[i + 1];

            if (k == "2") xGrid = toInt(v);
            else if (k == "3") yGrid = toInt(v);
            else if (k == "4") flipX = toInt(v) != 0;
            else if (k == "5") flipY = toInt(v) != 0;
            else if (k == "6") obj.rotation = static_cast<float>(toDouble(v));
            else if (k == "57") {
                // Groups: "1.2.3." dot-separated list.
                std::string cur;
                for (char c : v) {
                    if (c == '.') {
                        if (!cur.empty()) obj.groups.push_back(static_cast<uint16_t>(toInt(cur)));
                        cur.clear();
                    } else {
                        cur += c;
                    }
                }
                if (!cur.empty()) obj.groups.push_back(static_cast<uint16_t>(toInt(cur)));
            }
            else if (k == "155") { // scale
                const double s = toDouble(v, 1.0);
                obj.w = static_cast<float>(30.0 * s);
            }
        }

        // GD grid units: 30 px per cell, centred on cell corner.
        obj.x = static_cast<float>((xGrid + 0.5) * 30.0);
        obj.y = static_cast<float>((yGrid + 0.5) * 30.0);

        if (obj.w == 0.0f) obj.w = 30.0f;
        if (obj.h == 0.0f) obj.h = 30.0f;

        if (flipY) obj.rotation += 180.0f;
        // Key 4 is GD's horizontal flip. It does not rotate, it mirrors the
        // sprite about the object's own vertical axis, so it is carried on the
        // ObjectDef rather than folded into rotation.
        obj.mirrored = flipX;

        maxX = std::max(maxX, static_cast<double>(obj.x));

        if (obj.kind == sim::ObjectKind::Trigger) {
            sim::TriggerDef t;
            t.id = static_cast<uint16_t>(id);
            t.objectIndex = static_cast<int32_t>(world.objects.size());
            t.x = obj.x;
            t.y = obj.y;
            applyTriggerProps(t, kv);
            obj.triggerIndex = static_cast<int32_t>(world.triggers.size());
            world.triggers.push_back(t);
        }

        world.objects.push_back(std::move(obj));
    }

    // Only derive the length from parsed objects. With none, keep the
    // World default (10000) instead of maxX(0)+300 = 300, which made
    // stepTick() complete the level on the first tick.
    if (!world.objects.empty()) {
        world.header.levelLength = maxX + 300.0;
    }
    world.header.objectCount = world.objects.size();
    world.header.triggerCount = world.triggers.size();

    world.buildSpatialIndex();
    world.buildGroupIndex();
    return world;
}

sim::World exportWorldFromPlayLayer(PlayLayer* layer) {
    if (!layer) return {};

    // PlayLayer has no m_levelString: the field lives on GJGameLevel, reached
    // through GJBaseGameLayer::m_level (which PlayLayer inherits).
    const std::string levelString =
        layer->m_level ? layer->m_level->m_levelString : std::string();
    if (!levelString.empty()) {
        std::string header, objects;
        if (decodeLevelString(levelString, header, objects)) {
            sim::World world = exportWorldFromLevelString(objects, header);
            if (!world.objects.empty()) return world;
            // Decoded objects half was empty/garbled: fall through to the
            // live object batch instead of searching a phantom level.
        }
    }

    // Fallback: extract the authored object batch from the live layer.
    sim::World world;
    for (GameObject* gobj : geode::cocos::CCArrayExt<GameObject*>(layer->m_objects)) {
        if (!gobj) continue;

        sim::ObjectDef obj;
        obj.id = gobj->m_objectID;
        obj.kind = classify(obj.id);
        obj.x = static_cast<float>(gobj->getPositionX());
        obj.y = static_cast<float>(gobj->getPositionY());
        obj.w = static_cast<float>(gobj->getContentWidth());
        obj.h = static_cast<float>(gobj->getContentHeight());
        obj.rotation = static_cast<float>(gobj->getRotation());
        world.objects.push_back(std::move(obj));
    }

    world.header.levelLength = layer->m_level ? layer->m_level->m_levelLength : 10000.0;
    world.header.objectCount = world.objects.size();
    world.buildSpatialIndex();
    world.buildGroupIndex();
    return world;
}

} // namespace fwa
