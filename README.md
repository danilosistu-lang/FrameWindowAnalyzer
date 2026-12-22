# FrameWindowAnalyzer (FWA)

Automated **Frame Window & CBF Sub-FP Counter**, **Dependent Pair Search**,
**Vulkan Compute Turbo** engine, **multi-bot Macro Importer**, and **APT-style
autonomous pathfinder** for Geometry Dash 2.2081 — built as a Windows x64 Geode
mod plus a standalone, zero-Geode-dependency CLI (`fwacli`).

```
Builds two artifacts:
  FrameWindowAnalyzer.geode   Windows x64 Geode mod (GD 2.2081, Geode 5.11.2)
  fwacli(.exe)                standalone CLI: count / solve / convert / verify / bench
```

---

## What it does

**Frame window counting.** Replays a macro through a bit-exact deterministic
simulator of GD 2.2081 physics, then for **every press/release** sweeps the
surrounding ticks and records:

| Field | Meaning |
|---|---|
| `earliestValidStep` / `latestValidStep` | the exact 240 Hz tick window in which the input still survives |
| `frameWindowWidth` | window width in vanilla ticks (`0` = only possible between frames) |
| `cbfEarliest` / `cbfLatest` / `cbfWidthTicks` | Click-Between-Frames sub-step window, subdividing each 1/240 s step into N sub-intervals |
| `difficulty` | `CBF Sub-FP` / `Sub-FP (CBF)` / `1f Frame-Perfect` / `2-3f Tight` / `Lenient` |
| `cbfOptimalExactTick` | centred (maximally robust) timing for that input |

**Dependent pair search.** Finds coupled click pairs `(i, j)`, runs a pruned 2D
joint `(ΔA, ΔB)` sweep with row-prefix memoization (an entire row is pruned in
O(1) when the player dies before `B`), then performs geometric analysis of the
resulting validity matrix:

* strict-dependence classification (outer-product test),
* maximum inscribed independent rectangle (histogram largest-rectangle),
* Chebyshev optimal centre (max L∞ distance to the nearest invalid cell),
* Viterbi/DP chain optimisation across overlapping pairs.

**Vulkan Turbo.** `window_sweep.comp` / `pair_sweep.comp` (GLSL 450) are
compiled to SPIR-V and embedded in `vulkan/shaders/compiled_shaders.hpp`, so
`vkCreateShaderModule` succeeds even when the Vulkan SDK is not installed. The
loader (`vulkan/vk_context.*`) resolves everything from `vulkan-1.dll` at
runtime — there is **zero build- or link-time dependency** on the Vulkan SDK.
Every GPU survivor and every boundary death is re-verified bit-exactly on the
CPU, and the whole backend falls back to a C++20 worker pool when no driver is
present.

**APT-style pathfinder.** Multi-threaded beam search with quantised state keys,
diversity-preserving beam pruning (25 % reserved for spatially distinct states),
kill-zone learning, portal-debt detection, item/counter trigger-chain goal
inference, decision-zone restart, and a `robustifyPlan` post-pass that re-centres
each input inside its measured window.

**TPS & Search Rate.** Stock Geometry Dash advances physics at a fixed 240
steps per second, so a "frame-perfect" input is a quarter of a millisecond wide.
FWA generalises every rate-dependent computation to an arbitrary rate between
**60 and 24 000 TPS**, with quick presets at 240 / 360 / 480 / 1000 / 2400 /
6000:

* **Macro TPS** — every `MacroSequence` carries the rate it is interpreted at.
  The TPS page shows the loaded or pathfinded macro's detected rate, event count
  and real-time length, and offers two conversions:
  * **Rescale / Convert to Target TPS** — remaps each event by its *exact*
    timestamp (`t = step / tps`, with sub-step offsets preserved to double
    precision), so real-time behaviour is unchanged; a `240 -> 6000 -> 240`
    round-trip is bit-exact.
  * **Keep Native / Raw Step Mapping** — leaves the step indices untouched and
    only changes the rate the macro is reinterpreted at, which is what you want
    when porting a macro whose frame numbering is already in the target domain.
* **Bot search TPS** — the pathfinder's `targetTps`. Physics steps scale by
  `240 / targetTps`, and every real-time constant (`kStartLead`, `minLead`,
  `maxLead`, `commitInterval`, `kFixedAhead`, retraction windows, minimum hold,
  minimum press cost) is scaled with it, so a 6000 TPS search keeps the same
  wall-clock decision cadence as a 240 TPS search instead of burning beam slots
  on 1/6000 s micro-flutter. Hold runs are enforced in ms, not steps.
* **Built-in TPS bypass override** — the engine drives its physics accumulator
  and queued button injection at `activeTps`, with a per-frame step cap
  (`maxStepsPerFrame`, default 64) so the UI stays responsive.
* **Replay mode** — *Match Bot Search TPS* replays through FWA's own step
  accumulation and input injection (no snapping), while *Quantize / Map to
  240 Hz* projects a high-rate macro back onto stock frames for compatibility
  testing.

The page carries its own guardrails: a high-rate warning once `searchTps >=
2400` (step volume, recommended press cost / minimum hold), and a conflict note
when another TPS bypass or CBF mod is present in the load order.

Sub-step precision is real, not cosmetic. Counting the same 10-input macro at
240 TPS and at 6000 TPS gives:

| Rate | `frameWindowWidth` | `widthMs` | 240 Hz-equivalent | `cbfWidthTicks` | `cbfWidthMs` |
|---|---|---|---|---|---|
| 240 TPS | 61 ticks | 254.1667 | 61.0000 | 62.875 | 261.9792 |
| 6000 TPS | 1501 ticks | 250.1667 | 60.0400 | 1502.875 | 250.4792 |

240 TPS can only report a window to whole 4.1667 ms ticks; 6000 TPS resolves the
same input to 1/6000 s, which is why the two differ by ~4 ms — exactly one stock
tick. The 6000 TPS sweep offset scales with the rate too (±30 ticks at 240 TPS
becomes ±750 steps at 6000 TPS, the same 125 ms each way). The NaN Precision
model converts widths at the rate the count actually ran at, while its 12-tier
boundaries stay in 240 Hz-frame terms (a lenient input is lenient at any rate).

**In-game overlay** (auto-activates after counting): world-space trajectory
colour-coded by difficulty (green ≥ 4f, yellow 2–3f, orange 1f, magenta CBF
sub-FP), timing-window brackets, CBF inner bars, optimal-centre diamonds,
bezier arcs linking dependent pairs, a HUD summary card with source-format badge
and bottleneck readout, and an interactive 2D validity-grid heatmap.

**Counting precision presets.** One selector instead of five sliders:

| Preset | Tick rate | Sub-steps | Polling | Sweep | Dependent pairs | Extras |
|---|---|---|---|---|---|---|
| Fast / Preview | 240 Hz | 4 | 960 HzP | ±12 | off | quick sanity counts |
| **Standard** (default) | 240 Hz | 10 | 2,400 HzP | ±24 | gap ≤ 90 | Syzzi CBF baseline |
| NaN Precision | 240 Hz | 10 | 2,400 HzP | ±30 | full, gap ≤ 180 | DP chain centering, GPU + CPU verify |
| Ultra Sub-FP | 240 Hz | 80 | 19,200 HzP | ±36 | full | sub-step pair refinement |
| Custom | any | 1–128 | — | any | any | every slider manual |

Editing any counting slider flips the label to **Custom**. The CLI mirrors this:
`fwacli count --preset nan|ultra|standard|fast|custom`, and explicit `--cbf` /
`--sweep` / `--pairs` switches override the preset.

**NaN Precision model** (`sim/nan_precision.*`). Converts geometry into a
probabilistic answer: per-input `w_ms = w_ticks·1000/240`, success probability
`p_i(σ) = erf(w_i / (2√2 σ))`, bivariate integration over every dependent-pair
validity matrix, Nerve Inflation `σ_nerve(x) = σ₀(1 + κx^γ)` (κ = 0.35, γ = 1.5,
σ₀ = 6.5 ms), and

```
P_clear      = ∏ p_k
E[T_attempt] = Σ t_k (∏_{m<k} p_m)(1 − p_k) + L · P_clear
E[T]         = E[T_attempt] / P_clear
```

with Brent/bisection on σ₀ ∈ [0.001, 200] ms for `E[T] = 24 h`. The result
reports `rawPrecisionSigmaPerSec` and `nerveInflatedSigmaPerSec` (σ/s), plus a
12-tier CBF tally (`0-1 Frames (>240Hz FP) (0.0-4.2ms)` … `13+ Frames`) with
expected click counts per tier, and exports the whole thing as JSON.

**Hitborders projection** (`sim/hitborders.*`). Four-colour collision envelope
drawn from the *same* ObjectDef data the physics collides against:

| Colour | Fill / outline | Meaning |
|---|---|---|
| White | `#FFFFFF` | player hitbox + inner core, macro trajectory, click nodes |
| Red | `#E61919` / `#FF3333` | lethal: spikes, saws, hazard bands, end wall, snap ledges |
| Blue | `#1A4DFF` / `#4D79FF` | standable: solid tops/floors, slopes |
| Green | `#19CC33` / `#4DFF66` | orbs, pads, portals, collision triggers |

**F8** toggles it in game; the F1 menu has the same toggle plus a 0–100 %
background dim slider (`hitborders-opacity`).

**Render Video page** (`src/ui/render_page.*`, `src/video_renderer.*`).
Macro source dropdown (pathfinded in-memory solution / currently loaded macro /
files in `macros/`), 1080p / 1440p / 4K at 60 or 120 FPS, hitborders mode
Off / Overlay on Gameplay / **Full Showcase** (0.0–4.5 s spec card → gameplay
with HUD → hitborders replay tail), and an ffmpeg export via a raw-RGBA pipe
(`libx264` or `h264_nvenc`, CRF 16, optional audio mux). If ffmpeg is absent the
renderer writes a numbered PPM/PNG sequence instead of failing.

**Pathfinder handoff.** A finished solve keeps the rate it was searched at (a
6000 TPS solve stays a 6000 TPS macro), is centred with `robustifyPlan`, and is
kept **in memory** as `SimPlanner::m_latestPathfindedMacro`.
`hasPathfindedMacro()` gates the **Use Pathfinded Macro** button in the F1 menu;
using it makes the in-memory solve the active macro for counting, F5 playback,
hitborders and video rendering, with the badge `[Pathfinded Solution — N inputs]`.
The **Auto-Use & Count After Pathfinder** setting (default on) promotes and
counts the solution automatically when a solve lands.

---

## Repository layout

```
CMakeLists.txt              fwa_sim + fwa_vulkan + fwacli + optional Geode mod
mod.json                    Geode manifest (settings, keybinds)
build.bat                   Windows build script (Ninja / MSVC 2022)
include/fwa/version.hpp

sim/                        deterministic simulator & analysis (no Geode/UI)
  gdmath.hpp                strict-FP helpers, GD constants, LCG, OBB tests
  containers.hpp            SmallVec / FlatMap / FlatSet / ArenaAllocator
  object_ids.hpp            GD object ID catalogue
  gd.hpp player.hpp world.hpp triggers.hpp
  world.cpp step.cpp physics.cpp collision.cpp collision2.cpp slopes.cpp
  rotation.cpp camera.cpp
  triggers_analyze/area/blocks/commands/fire/follow/groups/items/move/
  positions/state.cpp
  macro_ir.hpp macro_parsers.{hpp,cpp}      8-format import + GDR export
  cbf_model.{hpp,cpp}                        CBF sub-step model
  window_counter.{hpp,cpp}                   frame window & CBF counter
  dependent_pairs.{hpp,cpp}                  2D pair sweep + geometry + DP
  search*.{hpp,cpp} (10 TUs)                 APT-style beam search
  tps.hpp tps.cpp                            rate constants, ms/240-frame converters,
                                             macro rescale / quantize
  search_tps.cpp                             TPS-scaled hold / commit / press-cost rules
  robust.{hpp,cpp}                           window centring
  synthetic.{hpp,cpp}                        reproducible test worlds

vulkan/
  vk_min.hpp                 minimal private Vulkan ABI (zero SDK dependency)
  vk_context.{hpp,cpp}       runtime loader (LoadLibraryA / dlopen)
  vk_turbo_search.{hpp,cpp}  batched SSBO dispatch + CPU bit-exact verifier
  shaders/
    window_sweep.comp pair_sweep.comp
    compiled_shaders.hpp     embedded SPIR-V (regenerable via fwa_compile_shaders)
    compile_shaders.cmake

src/                         Geode mod layer
  main.cpp                  $modify hooks, F1–F8 hotkeys, Safe Mode, handoff wiring
  hitborder_view.*          in-game 4-colour projection (F8) + dim slider
  video_renderer.*          offscreen compositor + ffmpeg/libx264/nvenc exporter
  ui/render_page.*          Render Video page (source dropdown, resolution, mode)
  ui/tps_page.*             TPS & Search Rate page (macro rate, bot rate, bypass)
  offsets.hpp settings.* world_export.* player_state.* engine.*
  simplanner.*              background count / solve / repair jobs
  overlay.* editor.* ui/menu.*

tools/fwacli.cpp             CLI (count / solve / convert / verify / bench / --self-test)
tools/fetch_geode_headers.sh rebuild the type-check SDK (Geode 5.11.2 + GD 2.2081)
tools/geode_typecheck.sh     compile all 13 mod TUs against the real Geode headers
tools/win32-shim/            Win32 headers so a POSIX host can parse Geode's Win64 API

.github/workflows/build.yml  CI: type-check on Linux, build the .geode on Windows
```

---

## Building

### CLI only (any platform)

Requirements: CMake ≥ 3.25, a C++20 compiler. No Vulkan SDK needed.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target fwacli
./build/fwacli --self-test
```

### Build the mod (`.geode`) on Windows or Linux

On Windows, `geode build` (or `build.bat`) is all you need.

On Linux you can **cross-compile the same `.geode`** - no Windows machine
required. Geode drives clang against the MSVC ABI and pulls the Windows SDK
through `xwin`:

```bash
geode sdk install "$HOME/Geode"     # must match mod.json (5.11.2)
geode sdk install-linux             # clang -> MSVC-ABI toolchain + Windows SDK
geode sdk install-binaries          # prebuilt Windows binaries for the SDK
geode build                         # -> build-win/fwa.frame-window-analyzer.geode
```

A prebuilt artifact is checked in at `dist/fwa.frame-window-analyzer.geode`; it predates the latest popup restyle. Run `geode build` after pulling these UI changes to produce the updated `.geode`.

If the CLI's toolchain bootstrap fails (it needs `clang`, `lld`, and `xwin`;
`geode sdk install-linux --help` explains the pieces), you can still verify the
API surface without linking:

```bash
tools/fetch_geode_headers.sh "$HOME/sdk"   # one-time, ~40 s
tools/geode_typecheck.sh    "$HOME/sdk"    # expect: 13/13 TUs clean
```

`HARNESS_WARNINGS=1` additionally runs `-Wall -Wextra` over the mod sources.

### Windows (single script)

```bat
build.bat
```

With the Geode SDK installed, set `GEODE_SDK` and re-run `build.bat` — it also
builds and packages `FrameWindowAnalyzer.geode` into `build\dist\`.

```bat
set GEODE_SDK=C:\Users\you\Documents\Geode
build.bat
```

`GEODE_SDK` must point at the folder `geode sdk install` created — the one that
contains `CMakeLists.txt`, `cmake\`, `loader\` and `bin\`. The project pulls the
SDK in with `add_subdirectory()` and then calls `setup_geode_mod()`; it does
**not** `include()` anything from the SDK. (There has never been a
`cmake/Geode.cmake` in any Geode release — `setup_geode_mod` is defined in
`cmake/GeodeFile.cmake`, which only exists as a command once the SDK has been
added as a subdirectory.)

Common SDK problems and what they mean:

| Message | Fix |
|---|---|
| `include could not find requested file: .../cmake/Geode.cmake` | You are on an old `CMakeLists.txt`. This repo no longer includes it. |
| `Unknown CMake command "setup_geode_mod"` | Same cause: the SDK was never `add_subdirectory`-ed. |
| `No valid loader binary to link to` | `geode sdk install-binaries` |
| `Unable to find Geode CLI` | `geode sdk install`, and put `geode` on `PATH` |
| `Unable to detect platform` | Pass `-DGEODE_TARGET_PLATFORM=Win64` (only needed for cross-compiling) |
| `Mod ... is made for Geode version X but you have Y` | Update `"geode"` in `mod.json`, or `geode sdk update` to the matching version |
| `MSVC version is too old` | Geode 5.x needs MSVC 19.44+ (Visual Studio 2022 17.14+/2026) |
| `C1083: sys/wait.h: No such file` | Fixed in v1.3.1 — pull the current `src/video_renderer.cpp` |
| `warning C4099: struct/class mismatch` | Fixed in v1.3.1 — pull the current `sim/triggers.hpp` |

Pass `-DGEODE_DISABLE_CLI_CALLS=ON` to configure the mod without the CLI
dependency check. Building the mod never installs it into your GD folder
(`setup_geode_mod(... DONT_INSTALL)`); use `geode package` to deploy.

### Optional: regenerate embedded SPIR-V

```bash
cmake --build build --target fwa_compile_shaders
```

(Runs `glslangValidator`/`glslc` over `vulkan/shaders/*.comp` and rewrites
`compiled_shaders.hpp`.)

---

## CLI usage

```
fwacli count <macro> [--preset fast|standard|nan|ultra|custom]
                    [--pairs] [--cbf N] [--sweep W] [--vulkan]
                    [--threads N] [--json out] [--csv out]
                    [--macro-tps TPS] [--rescale-tps TPS]
                    [--search-tps TPS] [--quantize-240]
fwacli nan   <macro> [--sigma MS] [--target SEC] [--tiered-json]
                    [--macro-tps TPS]
fwacli hitborders [--macro <file>] [--csv out] [--json out]
fwacli solve  [--beam N] [--ticks N] [--out macro.gdr.json]
              [--search-tps TPS] [--press-cost C] [--min-hold-ms MS]
              [--quantize-240]
fwacli convert <macro> --to gdr|json [--out file]
fwacli verify  <macro>
fwacli bench   [--candidates N]
fwacli --self-test | --version
```

The `nan` subcommand prints the sigma solve (raw and nerve-inflated σ/s), the
expected completion time at the requested σ, and the 12-tier tally:


`count` accepts all eight macro formats (auto-detected):

| Format | Extensions / magic |
|---|---|
| GDR | `.gdr`, `.gdr.json` |
| Silicate | `.slc`, `SLCT` binary |
| xdBot | `.xd` |
| ReplayEngine | `.re`, `RE` binary |
| Mega Hack | `.mhr`, `.mhr.json` |
| Echo | `.echo`, `ECHO` binary |
| zBot | `.zbf` binary |
| TASBot | `.tas`, `TASB` binary, or plain text (`frame click p1`) |

Rate control from the CLI:

```
# Re-resolve the same macro at 6000 TPS, then count in that tick domain.
fwacli count macro.gdr.json --rescale-tps 6000 --cbf 4 --sweep 30

# Same macro, but project it back onto stock 240 Hz frames for a
# compatibility check (--quantize-240 wins over any replay rate).
fwacli count macro.gdr.json --rescale-tps 6000 --quantize-240

# Solve at 6000 TPS and verify the solution replays at its own rate.
fwacli solve --search-tps 6000 --beam 8
```

`count` reports the rate it actually worked in:

```
TPS              : macro 6000 TPS, sweep +-750 steps (125.0 ms each way)
Completed        : yes (71250 ticks)
Tightest input   : #0 (1502.8750 tick CBF width)
```

At 6000 TPS the same level takes 25x the steps of a 240 TPS run (71 250 vs
2 850) but exactly the same 11.875 s of real time, and lands the player in the
identical world position.

### Self-test (177 checks)

`fwacli --self-test` runs 177 assertions across fourteen suites: deterministic
physics (including `gdRound3` and the MSVC LCG), all eight parser round-trips,
the CBF sub-step model, window counting, dependent-pair geometry, the beam-search
pathfinder, the robustifier, Vulkan dispatch with CPU-parity verification,
counting-preset configurations, the NaN Precision model (monotonicity, nerve vs
raw, 12-tier sums), Hitborders classification + palette, offscreen video frame
compositing (palette pixels present, dim slider, showcase segment ordering),
TPS & search rate behaviour, and the CLI version surface. It exits non-zero if
anything fails.

The TPS suite covers: `stepScale` / `msPerStep` / `ticksToMs` / `to240Frames` /
`from240Frames` at 6000 TPS, rate clamping, macro rescaling (event count,
duration, timestamps to 1e-12 s, recomputed step indices), the lossless
`240 -> 6000 -> 240` round-trip, raw re-mapping, replay equivalence (exactly
25x steps, identical final position and real time), force-240 replay parities,
window counting at 6000 TPS (`widthMs` / `equiv240HzFrames` / scaled sweep),
quantize-to-240 counting, a full 6000 TPS beam search with replay verification,
min-hold/commit-window scaling, NaN Precision width conversion at 6000 TPS
(and that it no longer applies a stale 240 Hz constant), the frame step accumulator (exact 25 steps/frame
at 6000 TPS, exactly 1000 steps/s at 1000 TPS, 1/2 alternation at 360 TPS, cap
clamping), and the TPS-aware JSON/CSV columns.

---

## In-game keys

| Key | Action |
|---|---|
| F1 | Open the FWA menu (includes the **TPS & Search Rate** page) |
| F2 | Live pathfinder + auto count |
| F3 | Tick & window inspector / editor |
| F4 | Offline solve + count windows (at the configured search TPS) |
| F5 | Play loaded macro (TPS bypass arms automatically for non-240 macros) |
| F6 | Save normalised macro (`.gdr.json`) |
| F7 | Toggle post-count overlay |
| F8 | Toggle Hitborders projection |
| `[` / `]` | Cycle dependent pairs in the heatmap |

## Determinism notes

The simulator is built to match GD 2.2081 bit-exactly: IEEE-754 floats/doubles,
no FMA contraction (`/fp:precise /arch:SSE2` on MSVC, `-ffp-contract=off
-fno-fast-math` on Clang/GCC), `setYVelocity`-style
`round(v*1000)/1000` rounding, and the exact constant table (gravity
0.9581990242004395, cube impulse 11.180031776428223, base speed
5.7700018882751465, …). The Vulkan path is a throughput pre-filter only; the CPU
verifier is always authoritative.

## License

MIT (see `about.md`).
