# Frame Window Analyzer

**Automated Frame Window & CBF Sub-FP Counter, Dependent Pair Search, Vulkan Turbo Acceleration, Multi-Bot Macro Loader, and Autonomous Pathfinder.**

---

## Overview

Frame Window Analyzer (FWA) is a Geometry Dash 2.2081 Geode mod that answers a
simple question for every click in a macro: *how forgiving is this input,
really?*

It replays a macro through a deterministic simulator of the game's 240 Hz
physics, then measures — for every press and release — exactly how far the input
could move in either direction before the run dies. The result is a per-input
**frame window** (in vanilla ticks) and a **CBF sub-step window** (subdividing
each physics tick into up to 256 sub-intervals), classified as:

* **CBF Sub-FP** — only possible between frames,
* **Sub-FP (CBF)** — narrower than a single physics tick,
* **1f Frame-Perfect** — exactly one tick,
* **2–3f Tight**,
* **Lenient** — four or more ticks.

On top of that, FWA detects **dependent click pairs** — inputs whose timing
ranges interact — and maps each pair as a 2D validity grid, reporting the safe
inscribed rectangle, the Chebyshev-optimal centre, and chained offsets that
globally centre an entire macro.

## Features

* **8 macro formats** with auto-detection: GDR, Silicate, xdBot, ReplayEngine,
  Mega Hack, Echo, zBot, TASBot.
* **Bit-exact physics**: strict FP flags, GD constant table, `gdRound3`
  velocity rounding, all eight gamemode kinematics, slope/solid/hazard
  collision, and the full trigger machine (move/rotate/scale/follow, toggles,
  counters, item comparisons, spawn/stop/pause/resume, time warp, camera).
* **Vulkan Turbo**: GLSL 450 compute sweeps with embedded SPIR-V, a runtime-
  loaded `vulkan-1.dll` (no Vulkan SDK required), batched SSBO dispatch, and
  mandatory CPU verification of every survivor — with automatic CPU-pool
  fallback.
* **Autonomous pathfinder**: multi-threaded beam search with diversity pruning,
  kill-zone learning, missed-portal debt recovery, counter-goal inference and
  decision-zone restart.
* **Overlay**: colour-coded trajectory, timing brackets, CBF bars, pair arcs,
  and an interactive pair heatmap — activates automatically when counting
  finishes.
* **Standalone CLI** (`fwacli`) for headless counting, conversion, solving,
  benchmarking and a 58-assertion `--self-test`.

## Usage

| Key | Action |
|---|---|
| F1 | Open menu |
| F2 | Live pathfinder + auto count |
| F3 | Tick & window inspector |
| F4 | Offline solve + count |
| F5 | Play loaded macro |
| F6 | Export `.gdr.json` |
| F7 | Toggle overlay |

## Safe Mode

Safe Mode is on by default. Whenever the analyzer or macro playback touches an
attempt, stats, leaderboards and progress are isolated so runs can never be
submitted accidentally.

## Credits

Developed by the FWA Team. Simulator design is modelled on the APT (Auto Pathing
Tool) architecture: `sim::World` / `sim::Game` / `stepTick`, trigger command
stepping, and Zobrist/FNV1a state hashing.

MIT licensed.
