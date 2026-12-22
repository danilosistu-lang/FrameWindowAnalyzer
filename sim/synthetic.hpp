#pragma once

// Deterministic synthetic level generators used by fwacli --self-test and for
// reproducible benchmarking without shipping copyrighted level data.

#include <string>

#include "sim/world.hpp"
#include "sim/macro_ir.hpp"

namespace sim {

// A flat-ground grassy level: floor at y=0, a few blocks and spikes, exits far
// right. If `withCbfSection` is set, adds a wave corridor whose survival
// depends on sub-tick timing (used to exercise the CBF model).
World makeFlatTestWorld(double length = 4000.0, bool withCbfSection = false);

// A hand-authored macro that completes makeFlatTestWorld: jumps over the
// spikes at fixed ticks. If `jitter` is nonzero, each jump is offset by a
// deterministic pseudo-random amount to create tight windows.
MacroSequence makeTestMacro(const World& world, int32_t jitter = 0, uint32_t seed = 12345);

// Encode a macro in each of the 8 supported formats (for parser round-trip
// self-tests). `formatIndex` selects the format by MacroFormat enum value 1..8.
std::vector<uint8_t> encodeMacroForTest(const MacroSequence& macro, int formatIndex);

} // namespace sim
