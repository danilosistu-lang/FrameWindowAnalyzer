#pragma once

// Multi-format macro loading: auto-detection + parsers for all 8 formats.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sim/macro_ir.hpp"

namespace sim {

using BinaryView = std::vector<uint8_t>;

struct MacroLoadResult {
    bool ok = false;
    std::string error;
    MacroSequence macro;
};

// Detect the format from the filename extension + content heuristics.
MacroFormat detectMacroFormat(const std::string& filename, const uint8_t* data, size_t size);

// Load from raw bytes (format auto-detected from the optional filename hint).
MacroLoadResult loadMacroFromBytes(const uint8_t* data, size_t size,
                                   const std::string& filenameHint = "");

// Load from a file path on disk.
MacroLoadResult loadMacroFromFile(const std::string& path);

// Export a macro as GDR JSON text.
bool saveMacroAsGdr(const MacroSequence& macro, const std::string& path);

// Export ready-to-embed JSON used by the CLI report.
std::string macroToJson(const MacroSequence& macro);

// Sanitization pipeline shared by every parser: sorts, clamps sub-step offsets
// to [0.0, 0.999999], strips duplicate identical state edges, and sets the
// hasCbfSubsteps flag.
void sanitizeMacro(MacroSequence& m, uint32_t baseFpsSource = 0);

// Individual parsers (exposed for the self-test harness).
bool parseGdr(const uint8_t* data, size_t size, MacroSequence& out, std::string& err);
bool parseSilicate(const uint8_t* data, size_t size, MacroSequence& out, std::string& err);
bool parseXdBot(const uint8_t* data, size_t size, MacroSequence& out, std::string& err);
bool parseReplayEngine(const uint8_t* data, size_t size, MacroSequence& out, std::string& err);
bool parseMegaHack(const uint8_t* data, size_t size, MacroSequence& out, std::string& err);
bool parseEcho(const uint8_t* data, size_t size, MacroSequence& out, std::string& err);
bool parseZBot(const uint8_t* data, size_t size, MacroSequence& out, std::string& err);
bool parseTasBot(const uint8_t* data, size_t size, MacroSequence& out, std::string& err);

} // namespace sim
