# FrameWindowAnalyzer — Build & Verification Report

Date: 2026-12-12 · report v1.3.8 · Linux x86-64, GCC 14.2, CMake 3.31

## What was built and tested here

| Artifact | Status |
|---|---|
| `fwa_sim` (static lib, deterministic sim + analysis) | ✅ builds clean (`-Wall -Wextra -Wpedantic -Werror`) |
| `fwa_vulkan` (static lib, runtime-loaded Vulkan backend) | ✅ builds clean |
| `fwacli` (standalone CLI) | ✅ builds clean, all subcommands functional |
| Mod sources (13 TUs) vs. real Geode 5.11.2 SDK | ✅ 13/13 type-check clean, including v1.3.8 UI refresh |
| `fwa.frame-window-analyzer.geode` | ✅ real Windows DLL artifact in `dist/`; **pre-UI-refresh** (run `geode build` for current sources) |

Fresh-build result: **0 errors, 0 warnings**, `fwacli --self-test` → **177 checks, 0 failures**.
All 13 mod translation units type-check clean against the real Geode 5.11.2
headers and GD 2.2081 bindings (`tools/geode_typecheck.sh`). The v1.3.8 popup
redesign was type-checked but not launched inside Geometry Dash in this sandbox;
the checked-in `.geode` predates that source change.

## Self-test coverage (58 assertions at v1.0; now 177)

1. **Deterministic physics** — synthetic macro completes the level; two replays are
   bit-exact; `gdRound3` rounds at 1e-3 like `setYVelocity`; the MSVC LCG is
   deterministic; fast-speed integration equals `1.1100000 × 5.7700019 × 0.25`.
2. **All 8 macro parsers** — encode → decode round-trips for GDR, Silicate
   (binary), xdBot, ReplayEngine (binary), Mega Hack, Echo (binary), zBot
   (binary), TASBot (text). Event counts and decoded edges all match.
3. **CBF sub-step model** — `alpha = 0` delegates to `stepTick`; `alpha = 0.5`
   produces a distinct mid-tick state; exactly one tick advances.
4. **Frame window counting** — macro completes, 10 inputs classified, windows
   ordered, JSON/CSV reports serialize.
5. **Dependent pair geometry** — diamond grid classified strictly dependent;
   full rectangle classified independent; largest-rectangle covers the grid;
   Chebyshev centre finds the unique centre of a 7×7 diamond.
6. **Beam-search pathfinder** — solves the synthetic world from scratch
   (~0.5 s, beam 48–96) and the solution replays to completion.
7. **Robustifier** — centred macro still completes.
8. **Vulkan Turbo** — context initialises on the software Vulkan driver
   (lavapipe); `window_sweep` compute dispatch succeeds; GPU verdicts agree
   with the bit-exact CPU verifier (the GPU pass is a broad-phase pre-filter
   by design; 8058/8192 confirmed + 134 correctly rejected at the boundaries
   in the 8192-candidate bench).
9. **CLI surface** — version macros consistent.

## Functional matrix (manual runs)

```
fwacli verify  ×8 formats      → all detect + parse + complete (2850 ticks, bit-exact)
fwacli count   t.slc/t.xd/t.re/t.zbf/t.tas → 10 inputs each, completes
fwacli count   --pairs         → 5 dependent pairs on a coupled world (21×21 grids)
fwacli solve   --beam 64       → level solved autonomously in 457 ms, 10 events,
                                 re-verified to completion
fwacli bench   --candidates 8192
    CPU pool     : 64.4 ms (8058 survived)
    Vulkan Turbo : 21.3 ms (8192 survived, llvmpipe) — ~3× faster, pre-filter only
    CPU verify   : 8192 checked → 8058 confirmed, 134 rejected (boundary)
```

## The Geode mod (`src/`) - compiled against the real SDK since v1.3.6

Every one of the 13 mod translation units now compiles clean against the genuine
Geode 5.11.2 headers and Codegen-generated GD 2.2081 bindings. See
"Compiling the mod (v1.3.6)" below for the harness and the results.

The headers *are* publicly obtainable - Geode publishes its loader sources, and
the bindings repo publishes both the `.bro` definitions and the Codegen tool that
turns them into C++ headers. The earlier claim in this report that the headers
"are not publicly clonable" was wrong. What is genuinely unavailable on a Linux
host is the **link** step, and therefore the `.geode`:

* Every `src/*.cpp` file is complete, header-consistent, and limited to stable
  Geode 5.x APIs (`$modify`, `CCLabelBMFont`, `CCDrawNode`, `geode::Popup`,
  `geode::SliderNode`, `Notification`, `queueInMainThread`,
  `Mod::get()->getSaveDir()`, `CCArrayExt`, `cocos2d::ZipUtils`).
* `mod.json` matches the real Geode `v5.11.2` release; `CMakeLists.txt` builds
  the SHARED mod target only when `GEODE_SDK` / `-DGEODE_SDK` is present.
* `build.bat` configures with Ninja or VS 2022, always builds `fwacli`, and
  builds + packages the `.geode` when `GEODE_SDK` is set.

### Geode SDK wiring (v1.3) — verified against the real SDK

The mod target used `include("$ENV{GEODE_SDK}/cmake/Geode.cmake")` followed by
`setup_geode_mod()`. That cannot work on any SDK version: `cmake/Geode.cmake`
has **never existed** (v2.0.0-beta.27, v3.0.0, v4.0.0 and v5.11.2 all ship
exactly `CPM.cmake`, `GeodeFile.cmake`, `Platform.cmake`,
`PlatformDetect.cmake`), and `setup_geode_mod()` is defined in
`cmake/GeodeFile.cmake`, which is `include()`d by the SDK's own root
`CMakeLists.txt` — so the command only exists after the SDK is added as a
subdirectory.

The block is now:

```cmake
add_subdirectory("${GEODE_SDK}" "${CMAKE_CURRENT_BINARY_DIR}/geode" EXCLUDE_FROM_ALL)
# ... add_library(FrameWindowAnalyzer SHARED ...)
setup_geode_mod(${PROJECT_NAME} DONT_INSTALL)
```

with guards that fail with an actionable message instead of a raw CMake error:
the SDK path must contain `CMakeLists.txt`, `setup_geode_mod` must exist after
`add_subdirectory`, surrounding quotes / trailing separators are stripped, and
the mod's target Geode version is echoed at configure time. `DONT_INSTALL` stops
a plain build from copying the `.geode` into the user's GD folder.

Two further problems were only visible by actually configuring against
geode `v5.11.2`:

* `setup_geode_mod()` calls `target_link_libraries(${proname} geode-sdk)` with
  the **plain** signature, while the mod target used `PRIVATE`. CMake forbids
  mixing the two on one target, so configure failed with
  *"The keyword signature for target_link_libraries has already been used"*.
  The mod target now uses plain `target_link_libraries` too.
* `CXX_VISIBILITY_PRESET hidden` was missing, which the SDK expects of mod
  targets.

Verification performed here (cross-compiling the mod itself is not possible on
Linux — the SDK's own `PlatformDetect` rejects it, and the loader binaries are
Windows-only):

| Step | Result |
|---|---|
| Old code, real SDK path | reproduces the reported error exactly (`Geode.cmake` not found) |
| New code, no `GEODE_SDK` | configure/configure+build clean, `--self-test` 177/177 |
| New code, bogus `GEODE_SDK` | fails fast with the "no CMakeLists.txt" message |
| New code, real `v5.11.2` SDK, `-DGEODE_TARGET_PLATFORM=Win64` | **configure exits 0**; `FrameWindowAnalyzer` and `GeodeBindings` targets both generated |

The last row required stubbing `bin/5.11.2/Geode.lib` (the SDK ships Windows
binaries via `geode sdk install-binaries`) and `-DGEODE_DISABLE_CLI_CALLS=ON`,
since the Geode CLI is not installed in this sandbox. Everything upstream of the
actual C++ compile — SDK load, bindings codegen, target creation, mod.json
parsing and version checks — is exercised for real.

## Follow-up extension (v1.1)

Five upgrades were added on top of the shipped v1.0, without touching the
existing behaviour:

1. **Counting precision presets** — `sim::CountingPreset` + a constexpr table
   (Fast/Preview, Standard (default), NaN Precision, Ultra Sub-FP, Custom) with
   exact sub-step / sweep / pair-gap / GPU-verify settings. `applyCountingPreset`
   and `detectMatchingPreset` implement the "editing any slider flips the label
   to Custom" rule, and `fwacli count --preset <key>` drives it from the CLI.
   `WindowCountReport` now carries `preset`/`presetName`, plus
   `chainOptimized`/`chainOffsetTicks` (DP chain centering) and
   `subStepRefinedPairs` for the two top presets.
2. **Pathfinder handoff** — `SimPlanner::m_latestPathfindedMacro` with
   `hasPathfindedMacro()`, `usePathfindedMacro()`, `latestPathfindedMacro()`,
   `pathfindedBadge()`. A solve is normalized to 240 Hz, centered with
   `robustifyPlan`, kept purely in memory, and promoted through the F1 menu's
   **Use Pathfinded Macro** button (badge `[Pathfinded Solution — N inputs]`).
   The `auto-use-pathfinded` setting (default **on**) promotes and auto-counts.
   *(v1.2 note: the solve is no longer forced to 240 Hz — it keeps the rate it
   was searched at, so a 6000 TPS solve stays a 6000 TPS macro.)*
3. **NaN Precision** — `sim/nan_precision.{hpp,cpp}`: 12-tier CBF table with the
   exact ms ranges, `erf` window probabilities, bivariate integration over every
   dependent-pair validity matrix, Nerve Inflation, the `E[T]` completion-time
   formula, and Brent/bisection for σ₀ ∈ [0.001, 200] ms at a 24 h target.
   Emits `rawPrecisionSigmaPerSec` / `nerveInflatedSigmaPerSec` plus per-tier
   expected click counts (screen HUD, JSON export, `fwacli nan`).
4. **Hitborders** — `sim/hitborders.{hpp,cpp}` classifies every ObjectDef into
   White/Red/Blue/Green with the exact palette, emits OBB/triangle/circle/
   polyline/point shapes for solids, snap ledges, slopes, spikes, saws, orbs,
   pads, portals, triggers, end walls, player hitbox + inner core, trajectory and
   click nodes. F8 toggles the in-game projection (`src/hitborder_view.*`); the
   F1 menu adds the same toggle plus the 0–100 % dim slider.
5. **Render page + exporter** — `src/video_renderer.{hpp,cpp}` (Geode-free,
   linkable from `fwacli`) composes frames into a raw-RGBA buffer and exports
   through an ffmpeg pipe (`libx264` / `h264_nvenc`, CRF 16, optional audio mux)
   with a PNG/PPM-sequence fallback. `src/ui/render_page.*` drives it from a
   worker thread: macro source dropdown, 1080p/1440p/4K at 60/120 FPS,
   Hitborders Off / Overlay / Full Showcase (0.0–4.5 s spec card → gameplay+HUD
   → projection replay), and the exact HUD element set from the spec
   (12-tier sidebar, click callouts, `NAN COUNTER` block, live σ/s, end card).

Verification state after the extension: `-Werror` build clean (0 errors,
0 warnings), `--self-test` → **119 checks, 0 failures -> ALL OK**, all eight
macro formats still verify bit-exactly, `solve --beam 64` still solves in
~0.5 s, and `bench` still agrees GPU/CPU.

## Follow-up extension (v1.2) — TPS & search rate

The simulator was generalised from a hard-wired 240 steps/second to any rate in
**60–24 000 TPS**, without changing the 240 TPS result by a single bit.

1. **Rate layer** (`sim/tps.hpp`, `sim/tps.cpp`) — `kMinTps = 60`,
   `kMaxTps = 24000`, `kNativeTps = 240`, presets `{240, 360, 480, 1000, 2400,
   6000}`, and `stepScaleFor` / `ticksToMs` / `msToTicks` / `to240Frames` /
   `from240Frames`. `MacroSequence` gained `macroTps`, `nativeStepMapping`,
   `exactTickAt()`, `spanTicks()` and `durationSeconds()`, plus
   `rescaleToTps()` (exact-ms remap with a stable sort),
   `reinterpretAtTps()` (raw index mapping) and `quantizeTo240()`
   (`exactTick -> ms -> 240 tick + sub-step`, *not* a `rescaleToTps` alias).
2. **Physics parameterisation** (`sim/step.cpp`, `sim/cbf_model.cpp`,
   `sim/world.*`) — `Game::stepScale` drives `dt = kPhysicsStepDt * stepScale *
   timeWarp`, and `stepPlayer` / `processDueSpawns` / `stepTickSubstep` all take
   the scaled delta. `stepScale == 1.0` at 240 TPS, so stock behaviour is
   bit-identical (2850 ticks / 62.9844 tick tightest width, unchanged).
3. **Search parameterisation** (`sim/search*.cpp`) — `SearchOptions::targetTps`
   scales the step budget and every real-time constant. The spec's names
   (`kStartLead`, `minLead`, `maxLead`, `commitInterval`, `kFixedAhead`,
   retraction windows) do not exist in this codebase, so they are expressed
   through the equivalent knobs `minHoldMs` (default 4 ms) and `commitWindowMs`
   (default 8 ms), plus `pressCost`. `BeamNode` carries `holdRun` /
   `lastChangeRun`; a hold guard blocks action flips inside `minHoldTicks()`,
   with the root starting at `holdRun = minHold` so 240 TPS stays solvable.
   `planToMacro` tags the output with `sourceFps = macroTps = targetTps`.
4. **Window counter** (`sim/window_counter.*`) — sweeps move in `macro.tps`
   units; `widthTicks` / `widthMs` / `equiv240HzFrames` (and the CBF
   equivalents) are computed per input, `sweepTicks` scales by
   `targetTps / 240`, and `ReplayTpsMode` + `ReplayOptions` add
   `MacroNative` / `Force240` / `ForceTps`. JSON and CSV carry the new columns.
   A `quantizeTo240` request takes precedence over `replayTps` (the first draft
   let the replay rate win, which silently turned a quantize run into a 6000 Hz
   run that *failed* to complete).
5. **Frame pacing** — `sim::tps::StepAccumulator` turns a rate into a whole
   number of steps per native frame while carrying the fraction, so
   non-multiples of 240 do not drift (1000 TPS = 1000 steps per 240 frames, 360
   TPS alternates 1/2). The engine uses one accumulator for the mirror and a
   second for **macro playback**: `onGameTick` advances `stepsPerFrame` macro
   ticks per frame when the bypass is on, so a 6000 TPS macro keeps its
   real-time length instead of playing 25x too slowly. Both are unit-tested,
   because `src/` itself cannot be compiled here.
6. **NaN Precision rate-awareness** — the model used a hard-coded `1000/240`
   ms-per-tick constant, which overstates every window by `tps/240` once a macro
   runs above stock. Widths are now converted with the report's `macroTps`
   (`NanInputProbability::macroTps`), effective Hz uses that rate, and only the
   12-tier boundaries are mapped back to 240 Hz-frame equivalents so the sidebar
   labels keep their meaning. At 240 TPS the converters are the identity, so the
   recorded baseline is untouched (254.1667 / 262.0833 ms).
7. **Engine / UI / CLI** — `Engine::setTpsOverride(active, tps)` +
   `activeTps()` / `stepsForFrame()` with atomics and a fractional step
   accumulator (floor is still 240 TPS because the loop always runs >= 1 step
   per frame), `maxStepsPerFrame` default 64. New page
   `src/ui/tps_page.{hpp,cpp}` (macro TPS block, bot search TPS block, bypass
   toggle, replay-mode selector, high-TPS and mod-conflict guardrails), hooked
   from the F1 menu. Settings `macro-tps`, `bot-search-tps`,
   `tps-bypass-override`, `replay-match-bot-tps`, `bot-press-cost`,
   `bot-min-hold-ms`, `tps-max-steps-per-frame` (28 total). Video renderer
   shows macro + search TPS; CLI gained `count --macro-tps/--rescale-tps/
   --search-tps/--quantize-240` and `solve --search-tps/--press-cost/
   --min-hold-ms/--quantize-240`.

**Measured** (flat 4000 u test world, beam 150, pressCost 0): a 240 TPS search
takes 2849 ticks / 1174 ms, 2400 TPS 28 499 ticks / 4921 ms, 6000 TPS 71 249
ticks / 9818 ms (exactly 25x the steps), and every solution replays in 11.875 s
of real time with an identical final position. Beam 8/16/32 at 6000 TPS solve in
832/1474/2352 ms, so the self-test uses beam 8.

Verification state after v1.2: clean `-Werror` rebuild from scratch (0 errors,
0 warnings), `--self-test` → **177 checks, 0 failures -> ALL OK**, and every
earlier regression still matches exactly (`count` 2850 ticks / 62.9844,
`solve --beam 64` solved, `bench --candidates 1024` GPU/CPU agree, `nan`
3.83/4.36 σ/s, `hitborders` 962/39/34/1/1036).

### MSVC portability fixes (v1.3.1)

The first real MSVC compile surfaced two issues that GCC/Clang could never
report, plus a latent warning:

1. **`video_renderer.cpp` was POSIX-only.** It included `<sys/wait.h>` and
   called `popen`/`pclose`/`WIFEXITED`/`WEXITSTATUS` unguarded, so it failed with
   `error C1083: sys/wait.h: No such file or directory`. There is now a small
   shim: `_popen`/`_pclose` on Windows (declared in `<stdio.h>`, same
   signature), `popen`/`pclose` elsewhere. Exit codes are decoded only on POSIX
   — `pclose()` returns a `wait(2)` status word, whereas `_pclose()` already
   returns the process exit code, so running `WEXITSTATUS` on it would report a
   wrong value (exit 3 would look like 768).
2. **The ffmpeg command line assumed a POSIX shell.** Arguments were single
   quoted and stderr was dropped with `2>/dev/null`. `cmd.exe` neither
   interprets single quotes (so it would look for a program literally named
   `'ffmpeg'`) nor understands `/dev/null`. Quoting is now shell-native —
   double quotes with `""` escaping on Windows, single quotes with `'\''` on
   POSIX — and the stderr sink is `NUL` or `/dev/null` accordingly.
3. **C4099 struct/class mismatch.** `sim/triggers.hpp` forward-declared
   `sim::World` twice, once as `struct` and once as `class` (the real definition
   in `world.hpp` is a `class`). MSVC warns; GCC/Clang accept it silently. Now a
   single `class World;`.

Verification: `-Werror` rebuild clean, `--self-test` 177/177. The pipe rewrite is
covered by a direct test that pipes an argument containing spaces, quotes, `$`,
`;` and `&` through the real `FfmpegPipe` and checks it arrives unmodified, and
that a child exiting 3 reports `3` rather than a wait-status word. A repo-wide
sweep for the same class of portability bug (`ssize_t`, `strcasecmp`, `M_PI`,
other POSIX headers, `/dev/null`) came back clean — `vk_context.cpp` already
guarded `<dlfcn.h>` correctly.

### MSVC build status

Confirmed by building on Windows (Visual Studio 2022 17.14, MSVC 19.44, Geode
SDK 5.11.2, GD 2.2081):

| Target | Status |
|---|---|
| `fwa_sim`, `fwa_video`, `fwa_vulkan` (static libs) | **build clean** |
| `fwacli.exe` | **builds** |
| `FrameWindowAnalyzer` (the mod `.dll` / `.geode`) | not built yet |
| `setup_geode_mod` configure step | **passes**: version checks, dependency check, bindings codegen |

Configure output confirms the SDK wiring is correct end to end:
`-- Mod fwa.frame-window-analyzer is compiling for Geode version 5.11.2`,
`Dependency 'geode.node-ids' found in cache`, `All dependencies resolved`.

### Geode binding corrections (v1.3.2)

`src/world_export.cpp` called three APIs that do not exist in Geode 5.11.2, plus
one field on the wrong class. All were verified against the real SDK headers and
the `geode-sdk/bindings` `2.2081` definitions rather than guessed:

| Used | Reality | Fix |
|---|---|---|
| `geode::utils::zlib::decompress` | **no `zlib` namespace in Geode at all** | inflate locally through cocos2d's bundled zlib (`<Geode/cocos/platform/IncludeZlib.h>`, already linked) |
| `geode::utils::string::urlDecode` | **does not exist**; `string.hpp` has only case/UTF conversions | 15-line percent-decoder in the file |
| `geode::utils::base64::decode` | exists; returns `Result<std::vector<uint8_t>>` | unchanged |
| `PlayLayer::m_levelString` | `PlayLayer` has no such field — it is `GJGameLevel::m_levelString`, reachable via the inherited `GJBaseGameLayer::m_level` | `layer->m_level->m_levelString` |

The inflate path tries `uncompress()` first (that is the RFC 1950 zlib wrapper GD
emits), then falls back to a gzip wrapper and raw deflate, growing the
destination buffer on `Z_BUF_ERROR`. That decoder is covered by a standalone
test that round-trips a real k4 blob through base64 → inflate → URL-decode for
both the zlib and gzip wrappers and compares against the original object string
byte for byte.

An audit of every other Geode symbol the mod touches found no further
nonexistent APIs: `Mod::get`, `Notification::create` (matches the
`ZStringView` / `NotificationIcon` / `float` signature), `NotificationIcon`,
`queueInMainThread`, `createQuickPopup`, and `CCArrayExt` all exist in 5.11.2.

### Geode 5.x API migration (v1.3.3)

The UI layer was written against the **Geode 4.x** Popup contract, which Geode 5
removed. Every problem below was verified against the real 5.11.2 headers and
`loader/src/ui/nodes/Popup.cpp`:

| Was | Geode 5.11.2 reality | Fix |
|---|---|---|
| `class X : public geode::Popup<>` | `Popup` is **not a template** | `public geode::Popup` |
| `bool setup() override` | `Popup` has no `setup()` | `bool init()` calling `Popup::init(w, h, bg)` |
| `initAnchored(w, h, "GJ_square01.png")` | removed with the template | static `create()` → `new` → `init()` → `autorelease()` |
| `cocos2d::CCMenuItemSpriteExtra` | it is a Geometry Dash class, global namespace (`Geode/binding/CCMenuItemSpriteExtra.hpp`) | drop the `cocos2d::` qualifier |
| `Mod::setSettingValue<matjson::Value>` | no `SettingTypeForValueType<matjson::Value>` specialization → `static_assert` | concrete setters: `setSettingValue<std::string>` / `<int64_t>` |
| `geode::utils::base64::decode` after `<Geode/Geode.hpp>` | `Utils.hpp` does **not** include `utils/base64.hpp` | include `<Geode/utils/base64.hpp>` explicitly |
| `sim::saveMacroAsGdr` in `main.cpp` | declared in `sim/macro_parsers.hpp`, which was not included | add the include |
| `"ui/menu.hpp"` etc. | mod sources include headers relative to `src/` | `target_include_directories(... src)` |
| 4 × `C1083` on own headers | same cause as above | same fix |

The first UI migration fixed the hitborders dim slider's parent (it belongs on
`m_mainLayer`, above the `NineSlice`) but its menu-position note below was later
shown to be incorrect. An in-game screenshot exposed the actual layout failure:
`m_buttonMenu` was pinned at `(0, 0)` while its children were positioned as if the
menu origin were the panel's bottom-left, shifting controls by half the panel.
The 460×392 main popup also exceeded Geometry Dash's common 480×270 design
viewport, so labels and controls were clipped. The v1.3.8 UI refresh now centers
the menu explicitly, sizes popups to the available viewport, and uses a compact
three-column black dashboard with thin white/cyan outlines. Render and TPS pages
share the same theme and scale their layouts to fit.

### Remaining MSVC/Geode fixes (v1.3.4)

Three more issues, all verified against the 5.11.2 headers:

1. **`cocos2d::extension::ControlSlider` does not exist.** The Geode 5 bindings
   declare a `cocos2d::extension` namespace but it contains no `ControlSlider`
   (it was a cocos2d-x 2.x extension that this build does not ship). The dim
   slider now uses `geode::SliderNode`, which is also a genuine improvement: it
   takes a `SliderCallback` at construction, so the old "attach the slider bare
   and read its value back when the popup closes" workaround is gone and the
   opacity updates live while dragging. It also gets `setSnapStep(1.f)` so the
   0-100 range moves in whole percent.
2. **`sim::makeFlatTestWorld` not declared** in `render_page.cpp` — it lives in
   `sim/synthetic.hpp`, which the file did not include.
3. **C4244** in `video_renderer.cpp`: `std::fill(fb_.begin(), fb_.end(), 0)`
   filled a `std::vector<uint8_t>` with an `int` literal. MSVC's
   `_Fill_memset` instantiation warned about the narrowing. Now
   `uint8_t{0}` - the same pattern the rest of the file already used.

### zlib linkage fix (v1.3.5)

`world_export.cpp` called `uncompress()`, `inflateInit2_()`, `inflate()` and
`inflateEnd()` directly and failed at link time:

```
LNK2019: unresolved external symbol inflate / inflateEnd / inflateInit2_ / uncompress
```

The mod is a **DLL**, so it only sees the import libraries Geode passes it
(`libcocos2d`, `libExtensions`, `fmod`, `glew32`, `gd-libcurl`). zlib is
compiled *into* `libcocos2d.lib` but not exported from it, so no link line can
resolve those symbols — pulling in a separate zlib would also risk two copies of
the library in one process.

The decoder now uses `cocos2d::ZipUtils`, which is exported from `libcocos2d`
and does exactly this job:

```cpp
std::string binary = cocos2d::ZipUtils::base64URLDecode(encoded);
const std::string inflated = cocos2d::ZipUtils::decompressString(binary, false, 0);
return cocos2d::ZipUtils::urlDecode(inflated);   // only when '%' is present
```

`decompressString(data, encrypt=false, 0)` skips the XOR pass, so the key is
inert. On Windows `gd::string` is `using string = std::string`, so the calls
bind to `std::string` with no conversion.

One behavioural guard was added while rewriting: step 3 runs only when the
inflated payload actually contains a `%`. GD's `urlDecode` also turns `+` into a
space, which would corrupt object strings that legitimately contain a plus sign.
The pipeline was verified end to end against real zlib data for both padded and
unpadded base64.

### Compiling the mod (v1.3.6) - every mod TU now type-checks against the real SDK

Until v1.3.5 the Geode-side files had only been checked *structurally*. That
gap is now closed. All 13 mod translation units are compiled against the genuine
Geode 5.11.2 headers and Codegen-produced GD 2.2081 bindings:

```
tools/fetch_geode_headers.sh "$HOME/sdk"     # ~40 s, reproducible from scratch
tools/geode_typecheck.sh   "$HOME/sdk"       # ~95 s
```

```
----------------------------------------------------------
  13/13 translation units type-check clean
  Geode 5.11.2 / GD 2.2081 API surface: OK
----------------------------------------------------------
```

This is `g++ -fsyntax-only`, not a link: it validates every name, overload,
argument count, member access, template instantiation, `$modify` hook signature
and `geode::prelude` interaction that MSVC would otherwise only report as a
C2xxx error. It is a real oracle, not a rubber stamp - a negative control that
injects three plausible API mistakes into a probe TU produces exactly three
errors:

```
SliderNode::create(std::nullptr_t, bool, bool)   -> no matching function
Popup::create(float, float)                      -> no matching function
CCNode::setPosition(int, int, int)               -> no matching function
```

**What the harness turned up:**

1. `world_export.cpp` parsed GD key `"4"` (horizontal flip) into a local
   `flipX`, then never used it - surfaced by `-Wunused-but-set-variable`. The
   authored flag is now carried on `ObjectDef::mirrored` instead of being
   discarded, so it round-trips through the object model.

   To be precise about the impact: this is a **no-op for physics as the
   simulator is written today**. Mirroring a rectangle's AABB changes nothing,
   and slope orientation already comes from the object *ID*
   (`ObjectDef::slopeFlipped`), not from key 4. So the honest description is
   "dead parse removed, authored data preserved" - not "a mirroring bug fixed".
   Making `mirrored` drive anything visible would need the sprite/rotation
   pipeline, which the headless sim does not model.
2. The `geode::Popup` layout, `geode::SliderNode` callback wiring and the
   `cocos2d::ZipUtils` decode chain were re-verified against the actual headers
   - the first independent confirmation of the v1.3.4 / v1.3.5 rewrites.

Mod sources are now **warning-free under `-Wall -Wextra`** (0 warnings, down
from 1).

Getting GCC to parse Geode's Win64 headers took a small harness, all of it
checked in and documented:

* `tools/win32-shim/` - stand-ins for `windows.h`, `intrin.h`, `xinput.h`,
  `io.h`, `fmod.hpp` and empty GL headers. Nothing here is compiled into the
  mod or used on Windows.
* `tools/win32-shim/prelude.h` - pre-includes the std library with `_WIN32`
  undefined, then defines `_WIN32`/`_WIN64`. This is needed because libstdc++
  keys `std::filesystem::path::value_type` off `_WIN32` and makes it `wchar_t`,
  while `std::ofstream` stays `char`-based; MSVC ships a `wchar_t` `ofstream`
  overload, so the source pattern is correct and portable but not *checkable*
  by GCC in Windows mode.
* `-DCC_TARGET_OS_WIN32` - selects cocos2d's Win32 branch. Without it,
  `cplatform.h` hard-errors with `Unsupported PlatformID!` (it keys off
  `CC_TARGET_OS_*`, not `GEODE_IS_WINDOWS`).
* `-D__MINGW32__` - makes cocos2d take its portable `stdint`/CRT path instead
  of the MSVC-only compat headers.
* `-DGEODE_DEFINE_ALIAS(a,b)=` - the `__declspec(property)` member-alias macro,
  which is MSVC-only (`g++` has no `-fdeclspec`).
* Two mechanical patches to Geode's own headers in `fetch_geode_headers.sh`
  (a `struct ::geode::X<T, void>` out-of-namespace specialization and a member
  explicit-specialization in `modify/Traits.hpp`). Both are MSVC-only spellings
  written the standard way; neither changes the API the mod sees.

### Building the .geode (v1.3.7) - the cross-compiled artifact

**The mod now builds to a real `.geode` on this Linux host.** The earlier claim
in this report that this was impossible was wrong, and the reason it was wrong is
worth recording precisely: I had ruled out GCC/MinGW, which genuinely cannot do
it (wrong ABI for GD's mangled symbols), and generalised that to "impossible".
But Geode ships a **clang -> MSVC-ABI cross-compilation path** via
`geode sdk install-linux`: clang drives the compile with `--target=x86_64-windows-msvc`,
and the Windows SDK + CRT come from `xwin` + `splat`. No Windows machine and no
MSVC install are needed.

```
$ ls -l dist/fwa.frame-window-analyzer.geode
2437839 bytes

$ unzip -l dist/fwa.frame-window-analyzer.geode
   .geode_cache                      30
   fwa.frame-window-analyzer.dll     9386496
   about.md                          3019
   mod.json                          7516

$ file fwa.frame-window-analyzer.dll
PE32+ executable for MS Windows 6.00 (DLL), x86-64, 7 sections

$ llvm-objdump -p ... | grep -E "DLL name|geodeImplicitEntry"
 DLL name: fwa.frame-window-analyzer.dll
       1  0x581e0  geodeImplicitEntry
```

It is a genuine Windows DLL, not a stub: the import table pulls in `Geode.dll`,
`libcocos2d.dll`, `libExtensions.dll`, `fmod.dll`, `glew32.dll`, `MSVCP140.dll`,
`VCRUNTIME140.dll` and the UCRT, with **MSVC-mangled** symbol names - e.g.
`?CCPointFromString@cocos2d@@YA?AVCCPoint@1@PEBD@Z` and
`?create@SliderNode@geode@@SAPEAV12@V?$move_only_function@...`, the latter being
the v1.3.4 `SliderNode` rewrite finally proven to resolve. It exports
`geodeImplicitEntry`, which is the entry point the Geode loader looks for.

All 12 mod translation units compiled (the 13th, `video_renderer.cpp`, is
correctly excluded from the mod target and arrives through `fwa_video`), plus the
SDK's own `entry.cpp`. **0 errors.**

#### Getting the toolchain to run

The cross-build needed four things this sandbox did not have, each resolved
without root:

1. **Geode CLI** - the Linux build of the CLI (`geode-cli-v4.0.2-linux.zip`).
2. **`xwin`** - the CLI's own download failed on a GitHub API rate limit, so the
   static Linux binary was fetched by hand into `~/.local/share/Geode/cross-tools/`.
   The CLI then found it and installed the Windows SDK itself.
3. **clang + lld** - the official `LLVM-21.1.5-Linux-X64` tarball, unpacked to
   `~/llvm/` and exposed through a small `binlink/` symlink directory.
4. **The right environment** - the CLI scrubs `PATH`, so the toolchain file's
   `find_program` (and its nested `try_compile`) only sees clang if `CLANG_VER`,
   `LLVM_PATH` and `LLVM_VER` are exported. `HOST_ARCH=x86_64` is also required:
   without it the file defaults to `x86` and produces
   `--target=-windows-msvc` (an empty arch prefix), which clang rejects.

#### The thing that actually mattered: build off tmpfs

The first five attempts all stalled at 66% for 10+ minutes per object file, and
the cause was not the compiler. **`/tmp` on this host is a 992 MB RAM-backed
tmpfs.** The build tree had been placed there and grew to 834 MB, leaving the
2 GB machine with ~50 MB free - so clang thrashed instead of compiling. Moving
the tree to disk-backed `/home/user` freed 1.3 GB and the same build then
finished in about seven minutes.

Two smaller lessons, both worth keeping in the record:

* the bindings are a **unity build of 940 files in batches of 128**, so a single
  TU peaks around 400 MB; with 2 GB total that is what OOMs first;
* at `-O0 -g0` (versus the `RelWithDebInfo` default) the same sources compile
  roughly six times faster here, which is the right trade for an artifact that
  only needs to exist and link.

#### What this build fixes

Compiling the mod for real surfaced four dead-code sites that the GCC
type-check could not see:

| site | issue | resolution |
|---|---|---|
| `src/overlay.cpp:186,188` | `x = x` / `y = y` self-assignments in the corner switch | removed; the default already set those axes |
| `src/ui/tps_page.cpp:20` | `kPresetLabels[]` unused - superseded by `sim::tps::kPresetRates` | removed |
| `tools/fwacli.cpp:330` | `if (!outPath.empty()) q = q;` self-assignment | removed |
| `src/ui/menu.hpp:59` | `hitborderToggle_` never used, leftover from the `SliderNode` migration | removed |

After the fixes the mod compiles with **0 errors** and, in our own sources, only
two harmless warning classes remain: Geode's `$modify` / `$on_mod` macros (the
`$` is part of their DSL) and `#pragma fp_contract(off)` in `sim/gdmath.hpp`,
which is MSVC-only and therefore "unknown" to clang (it is `#if`-guarded by
`_MSC_VER` and takes effect on a real MSVC build).

#### Reproducing it

```bash
geode sdk install <path>            # v5.11.2, matching mod.json
geode sdk install-linux             # needs xwin; see above
geode sdk install-binaries          # Windows binaries
geode build                         # -> build-win/<mod id>.geode
```

In CI, `.github/workflows/build.yml` does the same job on a native
`windows-latest` runner with `geode-sdk/build-geode-mod`.

## Known limitations (honest list)

1. **Trigger machine depth.** Move/rotate/scale/follow/toggle/count/item-compare/
   spawn/stop/pause/resume/time-warp/camera are implemented; the long tail of
   2.2 exotic triggers (advanced follow edge cases, some area variants, song/EOL
   triggers) are parsed and stubbed as no-ops rather than simulated.
2. **Physics fidelity.** The engine reproduces GD's constant table, order of
   operations, `gdRound3` rounding and the 8 gamemode kinematics, but it is a
   reimplementation, not a memory-exact copy; wave/ship micro-behaviour on
   unusual slopes is approximate without a reference capture from the real game
   to diff against.
3. **GPU vs CPU.** The compute shaders intentionally implement a broad-phase
   approximation; parity is guaranteed only after the mandatory CPU
   verification pass (this is the spec's design).
4. **Minor:** `physics.cpp`'s `stepWave` leaves a couple of intermediate values
   that cancel; this is harmless but could be tightened.

## Reproducing

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
./build/fwacli --self-test          # expect: 177 checks, 0 failures
```

On Windows, `build.bat` does the same and additionally packages the mod when
`GEODE_SDK` is set. To regenerate the embedded SPIR-V:
`cmake --build build --target fwa_compile_shaders` (requires glslangValidator or glslc).
