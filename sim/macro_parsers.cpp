#include "sim/macro_parsers.hpp"
#include "sim/gdmath.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string_view>

namespace sim {

// ===========================================================================
// Minimal JSON reader (objects iterate their members in document order so
// numeric keys such as Mega Hack "meta.fps" and xdBot "frame" both work).
// ===========================================================================
namespace json {

struct Value;
using Object = std::vector<std::pair<std::string, Value>>;
using Array = std::vector<Value>;

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    bool b = false;
    double num = 0.0;
    std::string str;
    std::shared_ptr<Array> arr;
    std::shared_ptr<Object> obj;

    [[nodiscard]] bool isObject() const { return type == Type::Object && obj; }
    [[nodiscard]] bool isArray() const { return type == Type::Array && arr; }
    [[nodiscard]] bool isNumber() const { return type == Type::Number; }
    [[nodiscard]] bool isString() const { return type == Type::String; }
    [[nodiscard]] bool isBool() const { return type == Type::Bool; }

    [[nodiscard]] const Value* find(std::string_view key) const {
        if (!isObject()) return nullptr;
        for (const auto& kv : *obj) {
            if (kv.first == key) return &kv.second;
        }
        return nullptr;
    }

    [[nodiscard]] double numberOr(double fallback = 0.0) const {
        return isNumber() ? num : fallback;
    }
    [[nodiscard]] bool boolOr(bool fallback = false) const {
        if (isBool()) return b;
        if (isNumber()) return num != 0.0;
        return fallback;
    }
    [[nodiscard]] std::string stringOr(std::string fallback = {}) const {
        return isString() ? str : fallback;
    }
};

class Parser {
public:
    Parser(const uint8_t* d, size_t n) : p_(reinterpret_cast<const char*>(d)), end_(p_ + n) {}

    bool parse(Value& out) {
        skipWs();
        if (!parseValue(out)) return false;
        skipWs();
        return p_ == end_;
    }

    bool ok() const { return ok_; }

private:
    void skipWs() {
        while (p_ < end_ && (*p_ == ' ' || *p_ == '\t' || *p_ == '\n' || *p_ == '\r')) ++p_;
    }

    bool parseValue(Value& v) {
        if (!ok_) return false;
        skipWs();
        if (p_ >= end_) return fail();

        switch (*p_) {
            case '{': return parseObject(v);
            case '[': return parseArray(v);
            case '"': {
                v.type = Value::Type::String;
                return parseString(v.str);
            }
            case 't':
                if (match("true")) { v.type = Value::Type::Bool; v.b = true; return true; }
                return fail();
            case 'f':
                if (match("false")) { v.type = Value::Type::Bool; v.b = false; return true; }
                return fail();
            case 'n':
                if (match("null")) { v.type = Value::Type::Null; return true; }
                return fail();
            default:
                return parseNumber(v);
        }
    }

    bool parseObject(Value& v) {
        v.type = Value::Type::Object;
        v.obj = std::make_shared<Object>();
        ++p_; // {
        skipWs();
        if (p_ < end_ && *p_ == '}') { ++p_; return true; }
        while (p_ < end_) {
            skipWs();
            std::string key;
            if (!parseString(key)) return fail();
            skipWs();
            if (p_ >= end_ || *p_ != ':') return fail();
            ++p_;
            Value child;
            if (!parseValue(child)) return false;
            v.obj->emplace_back(std::move(key), std::move(child));
            skipWs();
            if (p_ < end_ && *p_ == ',') { ++p_; continue; }
            if (p_ < end_ && *p_ == '}') { ++p_; return true; }
            return fail();
        }
        return fail();
    }

    bool parseArray(Value& v) {
        v.type = Value::Type::Array;
        v.arr = std::make_shared<Array>();
        ++p_; // [
        skipWs();
        if (p_ < end_ && *p_ == ']') { ++p_; return true; }
        while (p_ < end_) {
            Value child;
            if (!parseValue(child)) return false;
            v.arr->push_back(std::move(child));
            skipWs();
            if (p_ < end_ && *p_ == ',') { ++p_; continue; }
            if (p_ < end_ && *p_ == ']') { ++p_; return true; }
            return fail();
        }
        return fail();
    }

    bool parseString(std::string& s) {
        if (p_ >= end_ || *p_ != '"') return false;
        ++p_;
        while (p_ < end_) {
            const char c = *p_++;
            if (c == '"') return true;
            if (c == '\\') {
                if (p_ >= end_) return false;
                const char e = *p_++;
                switch (e) {
                    case '"': s += '"'; break;
                    case '\\': s += '\\'; break;
                    case '/': s += '/'; break;
                    case 'b': s += '\b'; break;
                    case 'f': s += '\f'; break;
                    case 'n': s += '\n'; break;
                    case 'r': s += '\r'; break;
                    case 't': s += '\t'; break;
                    case 'u': {
                        if (p_ + 4 > end_) return false;
                        unsigned code = 0;
                        for (int i = 0; i < 4; ++i) {
                            code <<= 4;
                            const char h = *p_++;
                            if (h >= '0' && h <= '9') code |= unsigned(h - '0');
                            else if (h >= 'a' && h <= 'f') code |= unsigned(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') code |= unsigned(h - 'A' + 10);
                            else return false;
                        }
                        if (code < 0x80) s += static_cast<char>(code);
                        else if (code < 0x800) {
                            s += static_cast<char>(0xC0 | (code >> 6));
                            s += static_cast<char>(0x80 | (code & 0x3F));
                        } else {
                            s += static_cast<char>(0xE0 | (code >> 12));
                            s += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                            s += static_cast<char>(0x80 | (code & 0x3F));
                        }
                        break;
                    }
                    default: return false;
                }
            } else {
                s += c;
            }
        }
        return false;
    }

    bool parseNumber(Value& v) {
        const char* start = p_;
        if (p_ < end_ && (*p_ == '-' || *p_ == '+')) ++p_;
        bool any = false;
        while (p_ < end_ && std::isdigit(static_cast<unsigned char>(*p_))) { ++p_; any = true; }
        if (p_ < end_ && *p_ == '.') {
            ++p_;
            while (p_ < end_ && std::isdigit(static_cast<unsigned char>(*p_))) { ++p_; any = true; }
        }
        if (p_ < end_ && (*p_ == 'e' || *p_ == 'E')) {
            ++p_;
            if (p_ < end_ && (*p_ == '-' || *p_ == '+')) ++p_;
            while (p_ < end_ && std::isdigit(static_cast<unsigned char>(*p_))) ++p_;
        }
        if (!any) return fail();
        v.type = Value::Type::Number;
        v.num = std::strtod(std::string(start, p_).c_str(), nullptr);
        return true;
    }

    bool match(const char* lit) {
        const size_t n = std::strlen(lit);
        if (static_cast<size_t>(end_ - p_) < n) return fail();
        if (std::memcmp(p_, lit, n) != 0) return fail();
        p_ += n;
        return true;
    }

    bool fail() { ok_ = false; return false; }

    const char* p_;
    const char* end_;
    bool ok_ = true;
};

// Parse helper: parses bytes as JSON; returns false on syntax error.
bool parse(const uint8_t* data, size_t size, Value& out) {
    Parser p(data, size);
    return p.parse(out);
}

std::string escape(const std::string& s) {
    std::string o;
    o.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default: o += c;
        }
    }
    return o;
}

const char* typeName(MacroFormat f) { return nullptr; (void)f; }

} // namespace json

// ===========================================================================
// Small binary helpers
// ===========================================================================
namespace {

bool isJsonText(const uint8_t* data, size_t size) {
    for (size_t i = 0; i < std::min<size_t>(size, 64); ++i) {
        const char c = static_cast<char>(data[i]);
        if (c == '{' || c == '[') return true;
        if (!std::isspace(static_cast<unsigned char>(c))) return false;
    }
    return false;
}

std::string lowerExt(const std::string& filename) {
    const size_t dot = filename.find_last_of('.');
    if (dot == std::string::npos) return {};
    std::string ext = filename.substr(dot + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

uint32_t readU32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

uint8_t readU8(const uint8_t* p) { return p[0]; }

float readF32(const uint8_t* p) {
    uint32_t bits = readU32(p);
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

double readF64(const uint8_t* p) {
    uint64_t bits = 0;
    for (int i = 7; i >= 0; --i) bits = (bits << 8) | p[i];
    double d;
    std::memcpy(&d, &bits, 8);
    return d;
}

int32_t readI32(const uint8_t* p) { return static_cast<int32_t>(readU32(p)); }

// Converts an "event time in frames at fps" into step + subStepOffset at 240Hz.
void addEventFromFrames(MacroSequence& out, double frame, double fps,
                        bool down, bool player2) {
    if (fps <= 0.0) fps = 240.0;
    const double exactTick = frame * (240.0 / fps);
    MacroEvent e;
    e.step = static_cast<uint64_t>(std::max(0.0, std::floor(exactTick)));
    e.subStepOffset = gdClamp(exactTick - static_cast<double>(e.step), 0.0, 0.999999);
    e.timestampSec = frame / fps;
    e.down = down;
    e.player2 = player2;
    out.events.push_back(e);
}

// Reads a JSON number that may be a bool too.
double numField(const json::Value* v, double fallback = 0.0) {
    if (!v) return fallback;
    if (v->isNumber()) return v->num;
    if (v->isBool()) return v->b ? 1.0 : 0.0;
    return fallback;
}

bool boolField(const json::Value* v, bool fallback = false) {
    if (!v) return fallback;
    return v->boolOr(fallback);
}

const json::Value* firstArrayField(const json::Value& root,
                                   std::initializer_list<const char*> names) {
    for (const char* n : names) {
        const json::Value* v = root.find(n);
        if (v && v->isArray()) return v;
    }
    return nullptr;
}

} // namespace

const char* macroFormatName(MacroFormat f) noexcept {
    switch (f) {
        case MacroFormat::GDR: return "GDR";
        case MacroFormat::Silicate: return "Silicate";
        case MacroFormat::xdBot: return "xdBot";
        case MacroFormat::ReplayEngine: return "ReplayEngine";
        case MacroFormat::MegaHack: return "MegaHack";
        case MacroFormat::Echo: return "Echo";
        case MacroFormat::zBot: return "zBot";
        case MacroFormat::TASBot: return "TASBot";
        default: return "Unknown";
    }
}

const char* macroFormatExtension(MacroFormat f) noexcept {
    switch (f) {
        case MacroFormat::GDR: return "gdr";
        case MacroFormat::Silicate: return "slc";
        case MacroFormat::xdBot: return "xd";
        case MacroFormat::ReplayEngine: return "re";
        case MacroFormat::MegaHack: return "mhr";
        case MacroFormat::Echo: return "echo";
        case MacroFormat::zBot: return "zbf";
        case MacroFormat::TASBot: return "tas";
        default: return "bin";
    }
}

// ===========================================================================
// Sanitization
// ===========================================================================
void sanitizeMacro(MacroSequence& m, uint32_t baseFpsSource) {
    if (baseFpsSource > 0) m.sourceFps = static_cast<double>(baseFpsSource);

    for (MacroEvent& e : m.events) {
        e.subStepOffset = gdClamp(e.subStepOffset, 0.0, 0.999999);
    }

    std::stable_sort(m.events.begin(), m.events.end(),
        [](const MacroEvent& a, const MacroEvent& b) {
            if (a.step != b.step) return a.step < b.step;
            if (a.subStepOffset != b.subStepOffset) return a.subStepOffset < b.subStepOffset;
            if (a.player2 != b.player2) return a.player2 < b.player2;
            return a.down < b.down;
        });

    // Strip duplicate identical state edges (same step, same target state).
    bool p1 = false, p2 = false;
    std::vector<MacroEvent> cleaned;
    cleaned.reserve(m.events.size());
    for (const MacroEvent& e : m.events) {
        bool& cur = e.player2 ? p2 : p1;
        if (cur == e.down) continue; // no state change: drop the duplicate edge
        cur = e.down;
        cleaned.push_back(e);
    }
    m.events.swap(cleaned);

    bool hasSub = m.sourceFps > 240.001;
    for (const MacroEvent& e : m.events) {
        if (e.subStepOffset > 1e-6) { hasSub = true; break; }
    }
    m.hasCbfSubsteps = hasSub;
}

// ===========================================================================
// Format detection
// ===========================================================================
MacroFormat detectMacroFormat(const std::string& filename, const uint8_t* data, size_t size) {
    const std::string ext = lowerExt(filename);

    if (ext == "gdr" || filename.find(".gdr.json") != std::string::npos) return MacroFormat::GDR;
    if (ext == "slc") return MacroFormat::Silicate;
    if (ext == "xd") return MacroFormat::xdBot;
    if (ext == "re") return MacroFormat::ReplayEngine;
    if (ext == "mhr") return MacroFormat::MegaHack;
    if (ext == "echo") return MacroFormat::Echo;
    if (ext == "zbf") return MacroFormat::zBot;
    if (ext == "tas") return MacroFormat::TASBot;

    if (!data || size == 0) return MacroFormat::Unknown;

    // Magic heuristics for binary formats without extensions.
    if (size >= 4) {
        if (std::memcmp(data, "SLCT", 4) == 0) return MacroFormat::Silicate;
        if (data[0] == 'R' && data[1] == 'E') return MacroFormat::ReplayEngine;
        if (std::memcmp(data, "ECHO", 4) == 0) return MacroFormat::Echo;
        if (std::memcmp(data, "ZBOT", 4) == 0) return MacroFormat::zBot;
        if (std::memcmp(data, "TASB", 4) == 0) return MacroFormat::TASBot;
    }

    // TASBot plain-text: first non-comment line starts with a frame number.
    {
        std::string text(reinterpret_cast<const char*>(data), std::min<size_t>(size, 512));
        size_t pos = 0;
        while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\r' || text[pos] == '\n')) ++pos;
        if (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos]))) {
            const size_t eol = text.find('\n', pos);
            const std::string firstLine = text.substr(pos, eol == std::string::npos ? std::string::npos : eol - pos);
            if (firstLine.find('|') != std::string::npos ||
                firstLine.find("click") != std::string::npos ||
                firstLine.find("release") != std::string::npos ||
                firstLine.find("press") != std::string::npos) {
                return MacroFormat::TASBot;
            }
            // Bare "frame p1 p2" rows.
            if (firstLine.find("p1") != std::string::npos ||
                firstLine.find("p2") != std::string::npos) {
                return MacroFormat::TASBot;
            }
        }
    }

    if (isJsonText(data, size)) {
        // Look for distinctive keys.
        std::string text(reinterpret_cast<const char*>(data), std::min<size_t>(size, 4096));
        if (text.find("\"starting_seed\"") != std::string::npos) return MacroFormat::Echo;
        if (text.find("\"meta\"") != std::string::npos &&
            text.find("\"seed\"") != std::string::npos) return MacroFormat::MegaHack;
        if (text.find("\"macro\"") != std::string::npos &&
            text.find("\"fps\"") != std::string::npos) return MacroFormat::xdBot;
        if (text.find("\"inputs\"") != std::string::npos &&
            text.find("\"framerate\"") != std::string::npos) return MacroFormat::GDR;
        // Bare arrays of input records.
        if (text.find("\"frame\"") != std::string::npos) return MacroFormat::TASBot;
    }

    // zBot heuristic: header of two plausible floats then 5-byte records.
    if (size >= 8 && !isJsonText(data, size)) {
        float delta;
        std::memcpy(&delta, data, 4);
        if (delta > 0.0f && delta < 0.1f) {
            const size_t payload = size - 8;
            if (payload >= 5 && payload % 5 == 0) return MacroFormat::zBot;
        }
    }

    return MacroFormat::Unknown;
}

// ===========================================================================
// 1. GDR
// ===========================================================================
bool parseGdr(const uint8_t* data, size_t size, MacroSequence& out, std::string& err) {
    json::Value root;
    if (!json::parse(data, size, root) || !root.isObject()) {
        err = "GDR: invalid JSON root";
        return false;
    }

    out.sourceFormat = MacroFormat::GDR;
    const json::Value* fps = root.find("framerate");
    if (!fps) fps = root.find("fps");
    out.sourceFps = fps ? fps->numberOr(240.0) : 240.0;
    if (const auto* a = root.find("author")) out.author = a->stringOr();
    if (const auto* d = root.find("description")) out.name = d->stringOr();
    if (const auto* l = root.find("level")) out.levelName = l->stringOr();
    const json::Value* seed = root.find("seed");
    out.seed = seed ? static_cast<uint32_t>(seed->numberOr(0.0)) : 0u;

    const json::Value* inputs = firstArrayField(root, {"inputs", "frames", "macro"});
    if (!inputs) {
        err = "GDR: missing inputs array";
        return false;
    }

    for (const json::Value& e : *inputs->arr) {
        if (!e.isObject()) continue;
        const double frame = numField(e.find("frame"), 0.0);
        const bool downFlag = boolField(e.find("down"),
                                        e.find("hold") ? boolField(e.find("hold")) : true);
        const bool p2 = boolField(e.find("2p"), boolField(e.find("player2"), false));
        const double sub = numField(e.find("subframe"), 0.0);
        addEventFromFrames(out, frame + sub, out.sourceFps, downFlag, p2);
    }
    return true;
}

// ===========================================================================
// 2. Silicate  (JSON + binary "SLCT")
// ===========================================================================
bool parseSilicate(const uint8_t* data, size_t size, MacroSequence& out, std::string& err) {
    out.sourceFormat = MacroFormat::Silicate;

    if (size >= 4 && std::memcmp(data, "SLCT", 4) == 0) {
        // Header: "SLCT" | double fps | uint32 count | records
        // Record: { double frame; uint8 state; } (state: bit0 down, bit1 p2)
        size_t off = 4;
        if (size < off + 8 + 4) { err = "Silicate: truncated binary header"; return false; }
        out.sourceFps = readF64(data + off);
        off += 8;
        const uint32_t count = readU32(data + off);
        off += 4;

        for (uint32_t i = 0; i < count; ++i) {
            if (off + 9 > size) break;
            const double frame = readF64(data + off);
            off += 8;
            const uint8_t state = readU8(data + off);
            off += 1;
            addEventFromFrames(out, frame, out.sourceFps, (state & 1u) != 0, (state & 2u) != 0);
        }
        return true;
    }

    json::Value root;
    if (!json::parse(data, size, root)) { err = "Silicate: invalid JSON"; return false; }

    out.sourceFps = 240.0;
    if (root.isObject()) {
        if (const auto* fps = root.find("fps")) out.sourceFps = fps->numberOr(240.0);
        if (const auto* a = root.find("author")) out.author = a->stringOr();
        if (const auto* n = root.find("name")) out.name = n->stringOr();
        if (const auto* s = root.find("seed")) out.seed = static_cast<uint32_t>(s->numberOr(0.0));
    }

    const json::Value* inputs = root.isObject()
        ? firstArrayField(root, {"inputs", "frames", "macro"})
        : (root.isArray() ? &root : nullptr);
    if (!inputs) { err = "Silicate: missing inputs"; return false; }

    for (const json::Value& e : *inputs->arr) {
        if (!e.isObject()) continue;
        const double frame = numField(e.find("frame"), 0.0);
        const bool downFlag = e.find("holding")
            ? boolField(e.find("holding"))
            : boolField(e.find("down"), boolField(e.find("hold"), true));
        const bool p2 = boolField(e.find("player2"), boolField(e.find("2p"), false));
        const double sub = numField(e.find("subframe"), 0.0);
        const json::Value* timeV = e.find("time");
        const double storedFps = out.sourceFps > 0.0 ? out.sourceFps : 240.0;
        const double actualFrame = timeV ? timeV->numberOr(0.0) * storedFps : frame + sub;
        addEventFromFrames(out, actualFrame, storedFps, downFlag, p2);
    }
    return true;
}

// ===========================================================================
// 3. xdBot
// ===========================================================================
bool parseXdBot(const uint8_t* data, size_t size, MacroSequence& out, std::string& err) {
    json::Value root;
    if (!json::parse(data, size, root) || !root.isObject()) {
        err = "xdBot: invalid JSON root";
        return false;
    }

    out.sourceFormat = MacroFormat::xdBot;
    if (const auto* fps = root.find("fps")) out.sourceFps = fps->numberOr(240.0);
    if (const auto* a = root.find("author")) out.author = a->stringOr();
    if (const auto* n = root.find("name")) out.name = n->stringOr();

    const json::Value* arr = firstArrayField(root, {"macro", "actions", "inputs"});
    if (!arr) { err = "xdBot: missing macro array"; return false; }

    for (const json::Value& e : *arr->arr) {
        if (!e.isObject()) continue;
        const double frame = numField(e.find("frame"), 0.0);
        const bool downFlag = boolField(e.find("down"), boolField(e.find("holding"), true));
        const bool p2 = boolField(e.find("player2"), boolField(e.find("2p"), false));
        const json::Value* tv = e.find("time");
        const double fps = out.sourceFps > 0.0 ? out.sourceFps : 240.0;
        addEventFromFrames(out, tv ? tv->numberOr(0.0) * fps : frame, fps, downFlag, p2);
    }
    return true;
}

// ===========================================================================
// 4. ReplayEngine  (binary "RE" or bare float fps + JSON)
// ===========================================================================
bool parseReplayEngine(const uint8_t* data, size_t size, MacroSequence& out, std::string& err) {
    out.sourceFormat = MacroFormat::ReplayEngine;

    if (isJsonText(data, size)) {
        json::Value root;
        if (!json::parse(data, size, root)) { err = "ReplayEngine: invalid JSON"; return false; }
        if (root.isObject()) {
            if (const auto* fps = root.find("fps")) out.sourceFps = fps->numberOr(240.0);
            if (const auto* s = root.find("seed")) out.seed = static_cast<uint32_t>(s->numberOr(0.0));
        }
        const json::Value* inputs = root.isObject()
            ? firstArrayField(root, {"inputs", "macro", "replay"})
            : (root.isArray() ? &root : nullptr);
        if (!inputs) { err = "ReplayEngine: missing inputs"; return false; }
        for (const json::Value& e : *inputs->arr) {
            if (!e.isObject()) continue;
            addEventFromFrames(out, numField(e.find("frame"), 0.0), out.sourceFps,
                               boolField(e.find("down")), boolField(e.find("p2")));
        }
        return true;
    }

    size_t off = 0;
    if (size >= 2 && data[0] == 'R' && data[1] == 'E') off = 2;

    if (off + 4 > size) { err = "ReplayEngine: truncated"; return false; }
    out.sourceFps = static_cast<double>(readF32(data + off));
    off += 4;
    if (!(out.sourceFps > 0.0f && out.sourceFps < 10000.0f)) out.sourceFps = 240.0;

    if (off + 4 > size) { err = "ReplayEngine: missing record count"; return false; }
    const uint32_t count = readU32(data + off);
    off += 4;

    // Record: { uint32 frame; uint8 state; uint8 p2; } (6 bytes)
    for (uint32_t i = 0; i < count; ++i) {
        if (off + 6 > size) break;
        const double frame = static_cast<double>(readU32(data + off));
        off += 4;
        const uint8_t state = data[off]; off += 1;
        const uint8_t p2 = data[off]; off += 1;
        addEventFromFrames(out, frame, out.sourceFps, (state & 1u) != 0, (p2 & 1u) != 0);
    }
    return true;
}

// ===========================================================================
// 5. Mega Hack  (.mhr JSON)
// ===========================================================================
bool parseMegaHack(const uint8_t* data, size_t size, MacroSequence& out, std::string& err) {
    json::Value root;
    if (!json::parse(data, size, root) || !root.isObject()) {
        err = "MegaHack: invalid JSON root";
        return false;
    }

    out.sourceFormat = MacroFormat::MegaHack;
    double fps = 240.0;
    if (const json::Value* meta = root.find("meta")) {
        if (const auto* f = meta->find("fps")) fps = f->numberOr(240.0);
        if (const auto* s = meta->find("seed")) out.seed = static_cast<uint32_t>(s->numberOr(0.0));
        if (const auto* a = meta->find("author")) out.author = a->stringOr();
    }
    if (const auto* f = root.find("fps")) fps = f->numberOr(fps);
    out.sourceFps = fps;

    const json::Value* arr = firstArrayField(root, {"events", "inputs", "macro"});
    if (!arr) { err = "MegaHack: missing events array"; return false; }

    for (const json::Value& e : *arr->arr) {
        if (!e.isObject()) continue;
        const double frame = numField(e.find("frame"), 0.0);
        const bool downFlag = boolField(e.find("down"), boolField(e.find("holding"), true));
        const bool p2 = boolField(e.find("p2"), boolField(e.find("player2"), false));
        const json::Value* tv = e.find("time");
        addEventFromFrames(out, tv ? tv->numberOr(0.0) * fps : frame, fps, downFlag, p2);
        (void)e.find("x"); (void)e.find("y"); (void)e.find("accel");
    }
    return true;
}

// ===========================================================================
// 6. Echo  (JSON + binary "ECHO")
// ===========================================================================
bool parseEcho(const uint8_t* data, size_t size, MacroSequence& out, std::string& err) {
    out.sourceFormat = MacroFormat::Echo;

    if (size >= 4 && std::memcmp(data, "ECHO", 4) == 0) {
        // "ECHO" | uint32 seed | double fps | uint32 count | {uint32 frame, uint8 state}
        size_t off = 4;
        if (off + 4 + 8 + 4 > size) { err = "Echo: truncated binary header"; return false; }
        out.seed = readU32(data + off); off += 4;
        out.sourceFps = readF64(data + off); off += 8;
        if (!(out.sourceFps > 0.0 && out.sourceFps < 10000.0)) out.sourceFps = 240.0;
        const uint32_t count = readU32(data + off); off += 4;
        for (uint32_t i = 0; i < count; ++i) {
            if (off + 5 > size) break;
            const double frame = static_cast<double>(readU32(data + off)); off += 4;
            const uint8_t state = data[off]; off += 1;
            addEventFromFrames(out, frame, out.sourceFps, (state & 1u) != 0, (state & 2u) != 0);
        }
        return true;
    }

    json::Value root;
    if (!json::parse(data, size, root) || !root.isObject()) {
        err = "Echo: invalid JSON root";
        return false;
    }

    if (const auto* fps = root.find("fps")) out.sourceFps = fps->numberOr(240.0);
    if (const auto* s = root.find("starting_seed")) out.seed = static_cast<uint32_t>(s->numberOr(0.0));
    if (const auto* a = root.find("author")) out.author = a->stringOr();

    const json::Value* inputs = firstArrayField(root, {"inputs", "events", "macro"});
    if (!inputs) { err = "Echo: missing inputs"; return false; }

    for (const json::Value& e : *inputs->arr) {
        if (!e.isObject()) continue;
        const double frame = numField(e.find("frame"), 0.0);
        const bool downFlag = e.find("holding")
            ? boolField(e.find("holding"))
            : boolField(e.find("down"), true);
        const bool p2 = boolField(e.find("player_2"), boolField(e.find("player2"), false));
        const double sub = numField(e.find("sub_step"), 0.0);
        const json::Value* tv = e.find("time");
        const double fps = out.sourceFps > 0.0 ? out.sourceFps : 240.0;
        addEventFromFrames(out, tv ? tv->numberOr(0.0) * fps : frame + sub, fps, downFlag, p2);
    }
    return true;
}

// ===========================================================================
// 7. zBot  (.zbf binary)
// ===========================================================================
bool parseZBot(const uint8_t* data, size_t size, MacroSequence& out, std::string& err) {
    out.sourceFormat = MacroFormat::zBot;

    size_t off = 0;
    if (size >= 4 && std::memcmp(data, "ZBOT", 4) == 0) off = 4;

    // float delta  -> fps = 1 / delta ; float speedhack ; records {int32 frame; uint8 state}
    if (off + 4 > size) { err = "zBot: truncated header"; return false; }
    const float delta = readF32(data + off);
    off += 4;
    if (!(delta > 0.0f)) { err = "zBot: invalid delta"; return false; }
    out.sourceFps = 1.0 / static_cast<double>(delta);

    float speedhack = 1.0f;
    if (off + 4 <= size) {
        speedhack = readF32(data + off);
        off += 4;
        if (!(speedhack > 0.0f)) speedhack = 1.0f;
    }

    while (off + 5 <= size) {
        const int32_t frame = readI32(data + off);
        off += 4;
        const uint8_t state = data[off];
        off += 1;
        if (frame < 0) continue;
        // zBot state byte: bit0 = down, bit1 = player 2.
        addEventFromFrames(out, static_cast<double>(frame), out.sourceFps,
                           (state & 1u) != 0, (state & 2u) != 0);
    }
    return true;
}

// ===========================================================================
// 8. TASBot  (JSON, text "frame|p1|p2", binary "TASB")
// ===========================================================================
bool parseTasBot(const uint8_t* data, size_t size, MacroSequence& out, std::string& err) {
    out.sourceFormat = MacroFormat::TASBot;

    if (size >= 4 && std::memcmp(data, "TASB", 4) == 0) {
        // "TASB" | uint32 fps | uint32 count | {uint32 frame; uint8 p1; uint8 p2}
        size_t off = 4;
        if (off + 8 > size) { err = "TASBot: truncated binary header"; return false; }
        out.sourceFps = static_cast<double>(readU32(data + off)); off += 4;
        const uint32_t count = readU32(data + off); off += 4;
        if (!(out.sourceFps > 0.0)) out.sourceFps = 240.0;
        for (uint32_t i = 0; i < count; ++i) {
            if (off + 6 > size) break;
            const double frame = static_cast<double>(readU32(data + off)); off += 4;
            const uint8_t p1 = data[off]; off += 1;
            const uint8_t p2 = data[off]; off += 1;
            if (p1) addEventFromFrames(out, frame, out.sourceFps, true, false);
            if (p2) addEventFromFrames(out, frame, out.sourceFps, true, true);
        }
        return true;
    }

    if (isJsonText(data, size)) {
        json::Value root;
        if (!json::parse(data, size, root)) { err = "TASBot: invalid JSON"; return false; }
        if (root.isObject()) {
            if (const auto* fps = root.find("fps")) out.sourceFps = fps->numberOr(240.0);
        }
        const json::Value* arr = root.isObject() ? root.find("macro") : &root;
        if (!arr || !arr->isArray()) { err = "TASBot: missing macro array"; return false; }
        for (const json::Value& e : *arr->arr) {
            if (!e.isObject()) continue;
            const double frame = numField(e.find("frame"), 0.0);
            const bool downFlag = boolField(e.find("down"), boolField(e.find("click"), true));
            const bool p2 = boolField(e.find("player2"), boolField(e.find("p2"), false));
            addEventFromFrames(out, frame, out.sourceFps, downFlag, p2);
        }
        return true;
    }

    // Text format: lines of "frame|p1|p2" or "frame click p1".
    std::string text(reinterpret_cast<const char*>(data), size);
    std::istringstream ss(text);
    std::string line;

    while (std::getline(ss, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::string normalized = line;
        for (char& c : normalized) {
            if (c == '|' || c == '\t') c = ' ';
        }
        std::istringstream ls(normalized);
        double frame = 0.0;
        if (!(ls >> frame)) continue;

        std::string a, b;
        bool downFlag = true;
        bool p2 = false;
        if (ls >> a) {
            if (a == "click" || a == "press" || a == "1") downFlag = true;
            else if (a == "release" || a == "up" || a == "0") downFlag = false;
            if (ls >> b) {
                if (b == "p2" || b == "2" || b == "player2") p2 = true;
                else if (b == "p1" || b == "1" || b == "player1") p2 = false;
            }
        }
        addEventFromFrames(out, frame, out.sourceFps, downFlag, p2);
    }

    if (out.events.empty()) { err = "TASBot: no parseable lines"; return false; }
    return true;
}

// ===========================================================================
// Unified loading
// ===========================================================================
MacroLoadResult loadMacroFromBytes(const uint8_t* data, size_t size,
                                   const std::string& filenameHint) {
    MacroLoadResult res;
    if (!data || size == 0) { res.error = "empty macro data"; return res; }

    const MacroFormat fmt = detectMacroFormat(filenameHint, data, size);
    std::string err;

    bool ok = false;
    switch (fmt) {
        case MacroFormat::GDR:          ok = parseGdr(data, size, res.macro, err); break;
        case MacroFormat::Silicate:     ok = parseSilicate(data, size, res.macro, err); break;
        case MacroFormat::xdBot:        ok = parseXdBot(data, size, res.macro, err); break;
        case MacroFormat::ReplayEngine: ok = parseReplayEngine(data, size, res.macro, err); break;
        case MacroFormat::MegaHack:     ok = parseMegaHack(data, size, res.macro, err); break;
        case MacroFormat::Echo:         ok = parseEcho(data, size, res.macro, err); break;
        case MacroFormat::zBot:         ok = parseZBot(data, size, res.macro, err); break;
        case MacroFormat::TASBot:       ok = parseTasBot(data, size, res.macro, err); break;
        default:
            err = "unrecognized macro format";
            break;
    }

    if (!ok) { res.error = err; return res; }

    // Every parser normalizes event times into 240 Hz tick steps via
    // addEventFromFrames; make the IR's interpretation rate explicit so a
    // 6000 FPS source does not imply 6000 TPS steps.
    res.macro.macroTps = sim::tps::kNativeTps;
    res.macro.nativeStepMapping = true;

    sanitizeMacro(res.macro);
    res.ok = true;
    return res;
}

MacroLoadResult loadMacroFromFile(const std::string& path) {
    MacroLoadResult res;

    std::ifstream f(path, std::ios::binary);
    if (!f) { res.error = "cannot open file: " + path; return res; }

    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)),
                               std::istreambuf_iterator<char>());
    if (bytes.empty()) { res.error = "empty file: " + path; return res; }

    res = loadMacroFromBytes(bytes.data(), bytes.size(), path);
    if (res.ok && res.macro.name.empty()) res.macro.name = path;
    return res;
}

bool saveMacroAsGdr(const MacroSequence& macro, const std::string& path) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;

    const double fps = macro.sourceFps > 0.0 ? macro.sourceFps : 240.0;
    // exactTick() is expressed in macroTps steps, not 240 Hz ticks: convert
    // by the macro's own rate so a 6000 TPS macro exports at its true times.
    const double macroTps = sim::tps::clampTps(macro.macroTps);

    f << "{\n";
    f << "  \"format\": \"GDR\",\n";
    f << "  \"name\": \"" << json::escape(macro.name) << "\",\n";
    f << "  \"author\": \"" << json::escape(macro.author) << "\",\n";
    f << "  \"level\": \"" << json::escape(macro.levelName) << "\",\n";
    f << "  \"framerate\": " << fps << ",\n";
    f << "  \"seed\": " << macro.seed << ",\n";
    f << "  \"cbf\": " << (macro.hasCbfSubsteps ? "true" : "false") << ",\n";
    f << "  \"inputs\": [\n";

    for (size_t i = 0; i < macro.events.size(); ++i) {
        const MacroEvent& e = macro.events[i];
        const double exact = e.exactTick();
        const double frame = exact * (fps / macroTps);
        f << "    {\"frame\": " << static_cast<uint64_t>(std::floor(frame))
          << ", \"subframe\": " << (frame - std::floor(frame))
          << ", \"down\": " << (e.down ? "true" : "false")
          << ", \"2p\": " << (e.player2 ? "true" : "false")
          << ", \"step\": " << e.step
          << ", \"subStep\": " << e.subStepOffset << "}";
        f << (i + 1 < macro.events.size() ? ",\n" : "\n");
    }

    f << "  ]\n}\n";
    return static_cast<bool>(f);
}

std::string macroToJson(const MacroSequence& macro) {
    std::ostringstream o;
    o << "{\"format\":\"" << macroFormatName(macro.sourceFormat) << "\""
      << ",\"fps\":" << (macro.sourceFps > 0.0 ? macro.sourceFps : 240.0)
      << ",\"cbf\":" << (macro.hasCbfSubsteps ? "true" : "false")
      << ",\"seed\":" << macro.seed
      << ",\"eventCount\":" << macro.events.size()
      << ",\"events\":[";
    for (size_t i = 0; i < macro.events.size(); ++i) {
        const MacroEvent& e = macro.events[i];
        if (i) o << ',';
        o << "{\"step\":" << e.step << ",\"sub\":" << e.subStepOffset
          << ",\"down\":" << (e.down ? "true" : "false")
          << ",\"p2\":" << (e.player2 ? "true" : "false") << '}';
    }
    o << "]}";
    return o.str();
}

} // namespace sim
