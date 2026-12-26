#pragma once

// Unified macro intermediate representation for all supported bot formats.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "sim/gd.hpp"
#include "sim/tps.hpp"

namespace sim {

enum class MacroFormat : uint8_t {
    Unknown = 0,
    GDR,          // Geometry Dash Replay (.gdr / .gdr.json)
    Silicate,     // Silicate (.slc / JSON or binary)
    xdBot,        // xdBot (.xd / JSON)
    ReplayEngine, // ReplayEngine (.re / binary or JSON)
    MegaHack,     // Mega Hack Replay (.mhr / .mhr.json)
    Echo,         // Echo (.echo / JSON or binary)
    zBot,         // zBot (.zbf / binary)
    TASBot        // TASBot (.tas / JSON, text, or binary)
};

[[nodiscard]] const char* macroFormatName(MacroFormat f) noexcept;
[[nodiscard]] const char* macroFormatExtension(MacroFormat f) noexcept;

struct MacroSequence;

struct MacroEvent {
    uint64_t step = 0;          // Physics step index at the macro's TPS
    double   subStepOffset = 0; // Normalized [0.0, 1.0) within one 1/tps step
    double   timestampSec = 0;  // Exact elapsed time in seconds
    bool     down = false;      // true = press, false = release
    bool     player2 = false;   // false = P1, true = P2

    [[nodiscard]] double exactTick() const noexcept {
        return static_cast<double>(step) + subStepOffset;
    }

    // The exact time of this event when the enclosing macro runs at `tps`.
    [[nodiscard]] double exactTickAt(double tps) const noexcept {
        return exactTick() * (sim::tps::kNativeTps / sim::tps::clampTps(tps));
    }
};

struct MacroSequence {
    std::string name;
    std::string author;
    std::string levelName;
    MacroFormat sourceFormat = MacroFormat::Unknown;
    double      sourceFps = 240.0;
    // Rate the macro's step indices are expressed in. Stock macros are 240.
    // `sourceFps` records what the file claimed; `macroTps` is what the IR is
    // actually *interpreted* at (rescaled by rescaleToTps / kept raw by
    // keeping the native mapping).
    double      macroTps = 240.0;
    bool        hasCbfSubsteps = false;
    bool        nativeStepMapping = true;  // false once the macro was rescaled
    uint32_t    seed = 0;
    std::vector<MacroEvent> events;
    // Exclusive end of the simulated timeline. Search results use this when a
    // valid plan has no button transitions; event-only macros leave it unset.
    std::optional<uint64_t> endStep;

    // ---- TPS operations -------------------------------------------------
    // Interpret the current step indices at a different rate without touching
    // the indices ("raw step mapping"): the macro plays faster/slower in real
    // time but keeps its exact button pattern.
    void reinterpretAtTps(double newTps);

    // Rescale every event onto `targetTps`: timestamps are preserved to
    // sub-step precision, steps are rounded to the nearest step and the
    // residual is kept in subStepOffset. Events that collapse onto the same
    // step keep their relative order through a stable sort.
    void rescaleToTps(double targetTps);

    // Quantize to stock 240 Hz: each event snaps to its nearest 240 Hz tick
    // and the fractional remainder becomes the sub-step offset of that tick.
    void quantizeTo240();

    // Number of steps the macro spans at its own rate. An explicit end also
    // preserves the timeline of a valid macro with no button transitions.
    [[nodiscard]] uint64_t spanTicks() const noexcept {
        uint64_t last = endStep.value_or(0);
        for (const MacroEvent& e : events) last = std::max(last, e.step);
        return last;
    }
    // Real-time length at the current rate.
    [[nodiscard]] double durationSeconds() const noexcept {
        return sim::tps::ticksToMs(static_cast<double>(spanTicks()), macroTps) / 1000.0;
    }

    // Convert events into per-tick 2-bit button array (bit 0 = P1, bit 1 = P2)
    // plus optional sub-step arrival list per tick for CBF replay.
    std::vector<uint8_t> toTickButtons(uint64_t minTicks = 0) const;

    void clear() { events.clear(); endStep.reset(); }
    [[nodiscard]] size_t size() const noexcept { return events.size(); }
    [[nodiscard]] bool empty() const noexcept {
        return events.empty() && !endStep.has_value();
    }
};

} // namespace sim
