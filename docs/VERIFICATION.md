# Verification against the reference

The native engine is compared tick by tick with the verified C reconstruction
(`pre2_recon`) through the semantic traces of `verification/TRACE.md`.

## Definitive Engine migration

`DEF_REPORT` attributes prediction, native rendering, UI, framebuffer upload and presentation
to separate phases. The live game's `sim_step` counts sprite passes, including nested passes.
A wait or menu with no sprite pass contributes no steps, and one host frame can commit several.

Two 15-second runs of level 1 (widescreen, interpolation, Ryzen 9 7950X3D, dummy video and audio drivers with
software rendering, 901 intervals each) put prediction at 0.015 ms per picture on average and 0.17 ms at worst.
Native rendering took 0.057 ms with run-ahead and 0.053 ms without. No interval exceeded 17 ms. These figures
compare phases on one machine. They say nothing about a real display or a phone.

`runtime_determinism` and `run_ahead_exact_*` compare in-memory simulation, scene and PCM digests
at gameplay tick ends, nested frame ends and level restarts. The detector must report a deliberately
changed PCM byte as `step 32: audio`. The final-state assertions still run.

`presentation_independence` feeds the `level00.scn` key schedule plus SDL pad and touch
events at fixed logical times. It compares state digests and ordered sound requests at each
step and checks live state around output. The seven-draw variant uses the shell loop and SDL
presents with its fixed-step clock. The pack variant generates art in memory.

The regression baseline is the public port at `e1fdcad`, kept in a detached worktree.
The integration prototype has an independent Git root (`ccd1bb9`). At that root the
game, tests and tools had the same contents as the public port. The differences
were packaging, CI, README and executable bits. Fourteen changes through `1dce8d9`
were replayed by subsystem, keeping the public project, file names and distribution
scripts. The other independent control is the C reconstruction at `314aa21`. The library
pin is `65f5d2b1`. None of the three controls is needed to build or play the game.

The touch controller now delegates contact ownership, tap latching, button
sliding and stick geometry to the same pad as Aladdin. The editor, gesture
policy and polling stay here. Production touch controls lost 88 net lines.
The Windows SDL build passed all 80 tests including 29 behaviour checks
and the added active-stick resize regression.

Since `9329a90` the five changed platform files went from 982 to 940 lines
and from 70 to 66 direct SDL calls. The pose and replay tests added 67 net
lines separately. All 80 tests and five font-build checks passed on Windows,
along with 35 reference scenarios, 94 PNGs and 601 frames per display mode.
The boss replay now checks the shared catalog. The 76 authored pose variants
also exercise the engine's single-draw decision. A particle or a
different sprite between the arms must preserve every original draw.
These tests leave the faithful renderer and shipped art unchanged.

Run `pre2-behaviour-test <data> <corpus files> --catalog-report <directory>`
to check all published objects and cues in selected behaviour routes and
write the JSON report and stand-in captures. The boss test already enables
this check and requires one complete gorilla pose and one hero pose with
its animation and hurt blink both active. The replay exits 2 on a catalog
conflict or invalid reference.

[Platforms at `676d2e0`](https://github.com/missingno7/pre2_definitive/actions/runs/52814124420)
built and ran the platform self-test on Linux x86-64, Linux ARM64 and macOS
ARM64. The first macOS job was cancelled in the queue. The retry passed.
The workflow also built PortMaster, Switch and Vita packages. Those three
were not run on target hardware in this pass.

The clean Windows ZIP and the CI AppImage on a physical Raspberry Pi 5
each passed the dummy-driver self-test in 2.00 s for 120 frames with
44.1 kHz stereo. The debug APK contained both ARM ABIs and retained
`org.pre2.definitive`, version code 102. On an ARMv7 SM-T580 an isolated
test ID ran level 1 with touch movement and jump. Pause, layout editor,
level selection and return from background were exercised. The game
kept its process and position. Touch events came from ADB. No ARM64
Android hardware or physical console was tested in this pass.

The controller and display change since `b7e477d` removed 49 net lines from
three platform files. The same Windows comparison passed 35 scenarios,
94 PNGs and 601 frames in each mode. All 80 tests and the five font checks
passed. The gorilla manifest still validates with the new logical root support.

At `7ee1f4c`, direct SDL calls in the three changed platform files fell
from 54 to 46. [Platforms](https://github.com/missingno7/pre2_definitive/actions/runs/52803123165)
passed Linux x86-64, Linux ARM64, macOS ARM64, Switch and Vita. GitHub
could not allocate the first macOS runner. The retry succeeded. The
Windows ZIP and the ARM64 CI AppImage on a physical Raspberry Pi 5 both
passed `--platform-selftest` with dummy video, 120 frames in 2.00 s and
stereo output at 44.1 kHz. This checks device operation, not audible latency.

The clean Android debug APK contained SDL and the client for armeabi-v7a
and arm64-v8a. A second debug build changed only the application ID to
`org.pre2.definitive.migration` for the ARMv7 SM-T580. The process survived
two background transitions. The first Android activity wait stayed pending
although the game had focus and responded to touch. A repeat without the
wait restored the exact pause PNG. Touch opened the layout editor and Back
restored the same pause image. The temporary installation was removed.
No ARM64 Android hardware, Switch, Vita or console emulator was tested in
this pass.

The follow-up to `0cbcdc8` shares the bitmap publication and upload code with
Aladdin. It removes 41 net lines from eight client source files. Windows
passed 79/79 tests and 5/5 optional font checks. Repeating the comparison
below matched all 35 scenarios for both data sets, 94 presenter PNGs and
601 application frames per mode, including the final readbacks.

The decoded sprite path passed 80/80 Windows tests with the pinned public
engine archive. For each of GOG and floppy data, `render_indexed_sprites`
exercised 460 frames, both orientations, eight shifts, four horizontal
placements and three passes on a 322-pixel canvas. The test matched 71,760
direct draws with the byte renderer and confirmed that 16,560 exceptional
draws left the canvas untouched for that renderer. These counts describe the
test distribution, not the frequency of fallbacks during play. The 5/5 font
checks, 94 PNGs, 35 scenarios per data set and application comparisons also
passed with the local engine checkout.

### Repeating the comparison

Use a single-configuration CMake generator. Build the [offline tracer](../verification/README.md)
prerequisite first. Set `GAME_DATA` to a GOG game directory and `SDL3_DIR` to the SDL3
CMake package. If the detached control already exists, use its path and skip worktree creation.

```sh
git worktree add --detach ../pre2-baseline e1fdcad
cmake -S ../pre2-baseline -B build/reference -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSDL3_DIR="$SDL3_DIR" -DPRE2_GAME_DATA="$GAME_DATA" -DPRE2_BUILD_VERIFICATION=ON
cmake -S . -B build/native -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSDL3_DIR="$SDL3_DIR" -DPRE2_GAME_DATA="$GAME_DATA" -DPRE2_WERROR=ON
cmake --build build/reference
cmake --build build/native
ctest --test-dir build/reference --output-on-failure --no-tests=error
ctest --test-dir build/native --output-on-failure --no-tests=error
python -B verification/engine.py --data "$GAME_DATA" --reference build/reference \
  --native build/native --all --presentation --application
```

Add `--alternate-data PATH` for the floppy release and `--peer BUILD` for a third native
runner and presenter. For an engine outside the default locations, pass `--engine PATH`
to select its source tree. The application comparison uses dummy SDL video and a
fixed logical step. It requires the public executable name only in the baseline and
candidate. Keep all generated captures and traces in ignored build directories.

### Feature parity

| Area | Evidence on this branch |
|---|---|
| Simulation, input records, demo playback, codes, deaths, bosses and endings | 35 scenarios equal to the C tracer under the existing exclusions. Native traces byte-identical to both native controls. Four pilots also at 120 Hz and irregular cadence. The mutation test found the changed player field and detected a missing observation. |
| Original display and long runs | 35 frame comparisons, 35 displayed picture comparisons and 16 seeded soak runs passed the existing checks. The original timing and VGA exceptions below still apply. |
| Other game data | 35 floppy scenarios with frame and PCM hashes matched both native controls. The public port is the control for these data. |
| Faithful, Enhanced, Widescreen, cameras, prediction, transitions and palette | 94 identical presenter PNGs across three builds. The application additionally matched the public port for 601 frames and a final readback per mode (10 s at 60 Hz). The wide run reached a 352-pixel simulation view. The suite also exercises 480 and 640. |
| HD graphics and effects | Generated 2x terrain matched 36 frames, then 123,930 changed subpixels stayed within the intended mask and the HUD was unchanged. The gorilla test checks the joint and painter order for all 76 poses. The boss route report lists the script looks it saw. |
| Sound | Both boot routes yielded 290,976 identical PCM bytes each across the C control and all three native builds. Device-rate mixing, spatial effects and switching paths have separate tests. See Sound below for the limits of exact PCM comparisons. |
| Input, settings, progress | Rebinding, controller removal, pause, level selection, run-ahead response and layout tests passed. A v2 profile with integer scaling, secondary bindings and moved touch controls survived an unrelated edit. Application identifiers and storage paths are unchanged. |
| Menu output and filters | Pause, settings, layout editor and level selector across nearest, linear, pixel-art and contour reported zero mismatching pixels with both bitmap and optional font builds. Readback uses the existing neighbourhood comparison. |

### Second extraction and independent checks

The comparison spans public `e1fdcad`, integrated `24c10f3` and audited `316c762`
with engine `48e32ef8`. Counts include comments and blank lines in tracked
`.cpp` and `.hpp` files. SDL sites count lexical matches for `\bSDL_\w+\s*\(`,
including macros. These are source dependencies, not runtime call counts.

| Scope | Public | Integrated | Audited |
|---|---:|---:|---:|
| Application | 5,996 | 5,905 | 5,751 |
| Platform | 2,926 | 2,702 | 2,644 |
| Shell, including checks | 1,402 | 1,476 | 1,550 |
| Three directories | 10,324 | 10,083 | 9,945 |
| SDL sites / distinct names / files including SDL | 159 / 80 / 8 | 94 / 52 / 6 | 92 / 52 / 6 |
| All client source | 38,942 | 38,657 | 38,519 |
| Client tests | 12,921 | 13,572 | 13,604 |

The three extractions removed 266 net client lines. Lazy HD loading added 46.
Separating orchestration and diagnostics added 48, and the fractional-scale
readback check and span handling added 34. Net reduction since the first
integration was 138. Moving code from `main.cpp` (985 to 731) and `host.cpp`
(981 to 879) to other client files is included on both sides. The engine
gained 297 implementation lines and 78 test lines. Client tests gained 32.
No game, runtime, renderer, asset decoder or mixer sources changed in this pass.
See [ownership decisions](ARCHITECTURE.md#ownership-after-the-second-extraction).

Windows Release with warnings as errors passed 79/79 including 29 behaviour
tests. The optional SDL3_ttf build passed four menu captures and the platform
scenario. The comparison above was rerun on both data sets with the extra
native control. The engine passed 39/39 including SDL. Independent builds
against this engine passed Vlak 3/3, Dave 26/26 including the campaign, and
Overkill 91/91. MSVC 2022 without SDL and Clang 21 under WSL with SDL 3.4.2
passed 13/13 each with the data directory in the environment. The packaged
Windows executable passed the virtual pad, screen and loop checks.

#### Fractional HD scaling

The same 16 synthetic sheets were placed beside a private copy of the game
files. Each was an indexed 1024-square BMP with index `x % 16`. Tests used
level 0, Enhanced, nearest, a 960x600 window, dummy video, software rendering,
audio off and a 4 s script. Peak working set includes all process allocations.

| Windows ZIP | HD off, files decoded / MiB | HD on, files decoded / MiB |
|---|---:|---:|
| Before, `48052f0` | 16 / 61.70 | 16 / 82.44 |
| After, `cfb1929` | 0 / 37.77 | 1 / 58.68 |

The stress pattern exposed a false failure in both builds. With a fixed 50 Hz
step, 138,420 of 576,000 output pixels disagreed with the old floating-point
expectation. The [SDL software nearest sampler](https://github.com/libsdl-org/SDL/blob/fa2c02bb6e21974a89ea9824bc53c9932abe5f9c/src/video/SDL_stretch.c#L849-L865)
truncates the step before advancing to each pixel. After modelling that step
for software readback, `316c762` reported zero mismatches. All 200 source
PNGs and the final SDL readback were byte-identical to `48052f0`. The new
platform self-test also compares every RGB value of a two-axis stripe image
at a fractional ratio, including a source span with a spare word. No tolerance
or reference capture changed.

#### Windows playback after extraction

With the Direct3D 11 setup below, level 0 at 48 kHz, the Original path
used 0.828 s of process time on the public port and 0.812 s on `cfb1929`
over 15 seconds. The latter peaked at 73.48 MiB with a 45.8–57.5 ms queue.
A single Enhanced run varied enough to warrant paired repeats. Two 15 s
Enhanced runs per version, with the order reversed for the second pass,
gave the following ranges. Integrated builds recorded timing diagnostics.

| Build | CPU seconds | Peak MiB | Underruns |
|---|---:|---:|---:|
| Public | 0.781–0.828 | 72.87–72.95 | 0 |
| Earlier integration `48052f0` | 0.828–0.922 | 73.26–73.52 | 0 |
| Audited `316c762` | 0.672–0.969 | 73.02–73.27 | 0 |

Audited frame p99 was 17 ms, with no frame over 50 ms. Input processing
peaked at 0.305 ms and the pre-submit queue spanned 53.6–69.2 ms.
The small sample and overlapping ranges do not establish a CPU speedup.

#### Platform recheck

The [audited Platforms run](https://github.com/missingno7/pre2_definitive/actions/runs/52789985403)
built Linux x86-64, Linux ARM64, Switch and Vita from `316c762`. macOS ARM64
was cancelled before completing. All five jobs subsequently passed in the
[decoded sprite run](https://github.com/missingno7/pre2_definitive/actions/runs/52797920508)
at `4ff0e85` with engine `9c902644`. Both Linux jobs exercised the unpacked
program and AppImage. macOS ran its platform self-test. Switch and Vita were
cross-builds. The Windows ZIP from an independent local clone passed its
platform self-test. The pinned Windows build matched the same 35 scenarios
on both data sets, 94 PNGs and three 601-frame application checks.

The device and emulator results below are historical. See the current
controller and display checks at the top of this section.

- Raspberry Pi 5 ran the CI AppImage with dummy video and real audio at
  48 kHz for 12 seconds. It delivered 60.0 frames/s, 52.1–60.0 ms queued,
  zero underruns and an exact 1024x768 screen check.
- The physical SM-T580 ran the ARMv7 debug update under the isolated testing
  ID. Settings and progress SHA-256 values matched before and after the
  update. Opening the touch editor changed the pause screenshot. Back
  restored it byte for byte without changing either file. The unsigned
  release APK retained the public ID, code 102 and both ARM ABIs.
- The final 21 s emulator runs all returned zero with zero mismatched pixels
  and zero underruns. Yuzu delivered 60.1 frames/s at both 1280x720 and
  1920x1080. Vita3K delivered 60.0 at 960x544. These are isolated runs.
  See the separate intermittent emulator shutdown finding below.

### Timing and memory before the second extraction

Release builds ran level 0 with `--no-settings-file --mode widescreen --interpolate
--no-vsync --frame-cap 60 --volume 0` and each audio mode. These are individual runs.
CPU is process time. Peak working set includes graphics and runtime
allocations. The SDL queue measures audio before submission and excludes downstream
latency. Input timings cover event processing only.

| Windows x64, Direct3D 11, 48 kHz, 15 s | Frames/s | CPU s | Peak MiB | Queue range ms | Underruns |
|---|---:|---:|---:|---:|---:|
| Public, Original | 58.8 | 0.719 | 72.71 | 48.0–60.4 | 0 |
| Integrated, Original | 58.8 | 0.875 | 73.88 | 49.7–62.5 | 0 |
| Public, Enhanced | 58.8 | 0.672 | 72.34 | 49.4–62.0 | 0 |
| Integrated, Enhanced | 58.8 | 0.797 | 73.60 | 53.1–67.2 | 0 |

Integrated frame p99 was 17 ms in both cases. Maximum input processing time was
0.204 ms. The candidate recorded diagnostics. On the software renderer, disabling
blending for the opaque game layer reduced CPU from 2.00 to 0.78 s in a separate
15 s Original run (public 0.59 s). An Enhanced software run had a single 77 ms
frame with no underrun. The device-backed runs had no frames above 50 ms.

On Raspberry Pi 5 with dummy video and real PulseAudio via PipeWire at 48 kHz,
all four 30 s runs reached 59.8 frames/s with zero underruns. Public queue maxima
were 330.8 ms (Original) and 343.8 ms (Enhanced). The integrated stream took
310.8 and 318.2 ms to start before simulation. Queue p50/p95/max then measured
52/56/57.8 and 57/62/64.4 ms. This isolates the large initial spike from steady
play. With SDL dummy audio at 44.1 kHz, public underruns were 3/3 versus 3/1
on the integrated build. Those synthetic devices drifted even without frame stalls.

On the physical Pi's 1920x1080 KMSDRM display at 60 Hz with vsync, interpolation,
modern camera, smooth transitions and fades, both 30 s tests reached 59.9 frames/s.
Both readbacks reported zero mismatching pixels out of 2,073,600, and both had zero
underruns. Queue ranges were 51.4–65.3 and 51.9–66.0 ms. Process high-water marks
sampled after eight seconds were 95,568 and 95,440 KiB.

### Platform matrix

The [first Platforms run](https://github.com/missingno7/pre2_definitive/actions/runs/52782589316)
built the macOS, Linux and console packages. The [follow-up](https://github.com/missingno7/pre2_definitive/actions/runs/52783740905)
tests handheld startup. The table distinguishes execution from a successful link.

| Target | Checked | Still to check |
|---|---|---|
| Windows x64 | MinGW Release with warnings as errors. Public 73/73, prototype 75/75, integrated 79/79 and decoded sprites 80/80 with data. Clean ZIP allowlist, DLL checks, virtual gamepad self-test, Direct3D 11 and 48 kHz playback. MSVC 2022 SDL-free build and tests. | Physical controller button latency and acoustic latency |
| Linux x86-64 | GCC application, Clang SDL-free tests, tar and AppImage platform checks under WSL. Pinned SDL build and AppImage checks on hosted Linux. | Physical Steam Deck, gamescope, hotplug during play |
| Linux ARM64 | Native Raspberry Pi 5 build, display, audio and platform checks. 77 tests passed across the full and targeted runs, one GOG-specific asset test skipped without the matching original EXE. The first transfer omitted scenarios, so the margin test was rerun after restoring the fixtures. AppImage executed on Pi. | Pi 4 and other video drivers |
| PortMaster | ARM64 ZIP packaging, unpacked game started on Pi | Launcher and controls on a PortMaster device |
| Android ARMv7 | Physical SM-T580, isolated debug ID. Touch editor, pause, level selector, gameplay and background/foreground. Moved Jump and progress persisted across a test upgrade. | Upgrade from a production-signed APK |
| Android ARM64 | Debug and unsigned release builds, also built for ARMv7. Application ID `org.pre2.definitive`, version code 102. APK assets inspected, only licence files in the standard build. | ARM64 device and production signing |
| macOS ARM64 | Hosted build, install and platform self-test at `4ff0e85` | Interactive Retina display, sound and controller |
| Nintendo Switch | Homebrew cross-build, yuzu handheld and docked | Physical console, dock events and sleep |
| PlayStation Vita | Homebrew cross-build, Vita3K | Physical console, memory pressure, touch and sleep |

Data-free Windows and Linux test builds ran 12 tests successfully and skipped the
asset test by design. Production keys, original assets and private captures are
outside the tracked sources and packages.

### Console startup and limitations

The first two Platforms runs passed all five jobs. The follow-up built `48052f0`.
The later CLI alias `--integer_scaling` was tested locally with both UI variants.
The public signing configuration and workflow files are unchanged.

The first console builds showed an Enhanced audio underrun in the first ten
seconds. The console and `--handheld` path now presents the initial scene before
the real-time loop. On `48052f0` the measured first presentation was 89–121 ms in yuzu
and 48 ms in Vita3K, at zero logical time. No audio queue target was increased.

| Emulated homebrew at `48052f0` | Time | Output | Mismatching pixels | Underruns |
|---|---:|---|---:|---:|
| Switch handheld, yuzu | 21 s | 1280x720 | 0 | 0 |
| Switch docked, yuzu | 9 s | 1920x1080 | 0 | 0 |
| Vita, Vita3K | 21 s | 960x544 | 0 | 0 |

**Windows emulator shutdown.** A paired investigation used isolated
yuzu-cmd Mainline 636 (g60c9a3495, Vulkan), the local pre-integration NRO
(SHA-256 prefix `672ce7d14e3d0156`) and the Platforms binaries. All 62
instrumented runs wrote the final gameplay state and reported zero incorrect
pixels. Process exit was checked separately.

| Series | Older local NRO | Integrated NRO | Conditions |
|---|---:|---:|---|
| A | 0/4 | 0/4 | 9 s, debugger from launch, 720p |
| B | 0/6 | 1/6 | 9 s, debugger after 8 s, 720p |
| C | 0/16 | 0/6 | 4 s, debugger after 4 s wall time, 720p |
| D | 2/6 | 0/6 | 9 s, debugger after 10 s wall time, 720p |
| E | — | 1/8 | 9 s, debugger after 8 s, actual output 1080p |

Counts are abnormal exits / launches. A–D used `48052f0` for the integrated
binary. E used `cfb1929`. The emulator restored docked mode for E. The debugger
changes timing, especially from launch, so these runs cannot measure latency
or estimate a population crash rate. Two older exits and the E failure were
unhandled Windows `0xc0000005` exceptions on the host thread named `Mouse`,
attempting execution at address zero. B recorded the exception before thread
names were collected. NVDRV syncpoint assertions also occur on clean exits.

This reproduces the failure independently of the integration. The underlying
host teardown defect has not been isolated to a specific call. Do not mask
the process failure with a delay, a changed success code or a skipped check.
Real Switch lifecycle verification remains open.

## What is compared

- Reference: `pre2-ref-trace` (verification build) runs the reconstruction under the period
  machine model and writes one record per gameplay tick (`T`), per nested frame of a sequence
  (`N`: death bounce, exit/tally, cave, game-over screen) and per sequence start (`P`).
- Native: `tools/headless` (`pre2-headless`) runs the same scenario on `pre2-runtime` in logical
  time. It rebuilds the 64K DATA image from the typed `GameState`, using the labels of
  `pre2_sym.h`/`MODULE1.ASM` and the pointer conversions of STATE_MAP. It then writes the same
  records with a port of `ref_dump.c`. The tool holds no game logic.
- Each record compares these sections: core, input, player, life (FineScroll..6C0Bh), prog, cam,
  misc, audio (commands with source), and the 15 group hashes (slots, rope dots, flies,
  level-5 projectiles, entities, terrain, cave/proximity triggers, cells, effect sources, boss,
  level 5, level 9, flakes, map rows below MapRows). At `--trace-level full` the group lines are
  compared too (every live render slot, entity and trigger), and so are the record sequence and
  the markers.
- Input is the same on both sides: the scenario schedule is applied at tick begin (releases, then
  presses, in scan-code order, with the KeyboardIsr effects), and the pause script is applied the
  same way. Scenarios with `start keys` boot through the startup screens and the front end on
  both sides and type their keys at fixed logical times (verification/README.md, "Scenario
  directives"). `SlowTickCount@begin` and the tracer's assist taps are pinned from the reference
  trace (see Ignores).
- With `--frames` each T and N record also carries an `F` line: the hash of the faithful picture
  of that frame (`render_faithful`) against the reference's VGA image. With `--pictures` both
  sides write `V` lines, the sequence of distinct displayed pictures (see "Pictures").

## Commands

    source tools/dev/env.sh                                 # PRE2_GAME_DATA, tool paths
    cmake --build build/verification                        # pre2-ref-trace
    cmake --build build/verification --target ref-traces   # brief reference traces, once
    python tools/headless/run_all.py                        # state, 38 scenarios, about 4 minutes
    python tools/headless/run_all.py --full                 # full level: needs build/ht/ref/<name>.full
                                                            # (pre2-ref-trace --trace-level full)
    python tools/headless/run_all.py --frames               # state + F line per record (fresh tracer runs)
    python tools/headless/run_all.py --pictures             # V line sequences (fresh tracer runs)
    python tools/headless/run_all.py --soak 3000 --seed 1   # random input, levels 0..0Fh
    python tools/headless/run_all.py --only NAME ...        # a subset

Single comparisons: `verification/compare.py REF NAT [--ignore F] [--ignore-at KEY=F]
[--frames] [--frames-until SEG:TICK]`, `tools/headless/pictures.py REF NAT --latch
[--skip-ring | --ring-only] [--from-key K] [--until-key K]`, `tools/headless/pcm.py REF.pcm
NAT.pcm` (raw PCM, `pre2-ref-trace --pcm FILE` and `pre2-headless --pcm FILE`).

## Result

All 38 scenarios compare equal in the brief state comparison and with `--frames` (F line of every
record), and the first 35 with `--pictures`. The 23 original scenarios also compare equal at full
level.
Several were compared with `--nested-full` (every section on every nested frame): respawn,
exit_tally, warp_bonus, gameover, level05 and level09.

| Scenario | Records | Scenario | Records |
|---|---|---|---|
| level00 | 602 | respawn | 464 |
| level01 | 665 | exit_tally | 787 |
| level02 | 602 | warp_bonus | 876 |
| level03 | 728 | gameover | 452 |
| level04 | 980 | giveup | 146 |
| level05 | 854 | expert_new | 601 |
| level06 | 602 | attract (demo, 2842 ticks) | 3363 |
| level07 | 728 | fe_beginner | 201 |
| level08 | 602 | fe_expert | 201 |
| level09 | 603 | fe_code | 101 |
| level0A | 734 | fe_castle | 61 |
| level0B | 671 | fe_attract | 3363 |
| level0C | 608 | ending | 74 |
| level0D | 609 | ending_1993 | 74 |
| level0E | 609 | boss02 | 967 |
| level0F | 735 | boss02_defeat | 668 |
| fe_late_year | 101 | boss08 | 1030 |
| ropes | 1022 | checkpoint | 965 |
| killed_twice | 1364 | opening | 60 |

Soak (`--soak 3000`, seeds 1 and 2): all 16 levels compare equal with both (281 to 4270 records
each; level0B ends early with a game over, level0E finishes the level and runs the ending).

## Coverage

### Front end

- **fe_beginner, fe_expert**: boot through the startup screens, the menu, mode select (beginner,
  expert) and the world-map scroll-in into level 0.
- **fe_code**: an invalid code (2123, the stale '2' typed first), the error flash, then the valid
  code of level 5, into level 5.
- **fe_castle**: an invalid code, then the beginner code of level 8: beginner mode ends at the
  CASTLE picture instead of the level. A button returns to the menu, and mode select starts
  level 0.
- **fe_attract**: no key at the menu: the menu times out into the attract demo (2842 ticks,
  with 24 cave records).
- **fe_late_year**: the DOS date in 1996: the late-year credits page comes first and waits for the fire
  key, recording the inputs over the demo log meanwhile; then the usual start into level 0. That
  the log holds each input's own bit is checked by `runtime_startup` (the trace does not print it).
- The world map between levels is in exit_tally (exit, tally, world-map step, next level) and the
  fe_ scenarios.

### Ending

- **ending, ending_1993**: level 0Eh in expert mode, EndSignal FFh poked at 1:60. Level exit,
  THEEND with its button wait, the intro picture (shown only from clock year 1994 on: 1995 shows
  it, 1993 skips it), and the return to the front end (`stop-at-frontend`).

### Gameplay

- Boss fights: **boss02** (level 2 boss, beginner), **boss02_defeat** (BossEnergy poked to 1:
  the boss dies, state 6 to FFh at 0:69, and the level ends), **boss08** (level 8 boss, expert).
  The level 9 fight is in level09. The level 5 fight is in the generated scenarios only (family
  `tree`): it starts behind the cave passage, which level05 does not take.
- Found by a search with the native game as the model: **ropes** (seven ropes in one frame, which
  need more dots than there are) and **killed_twice** (a grenade kills a creature that is already
  dying, which then shows a frame of no size). **opening** is the charge in the first frame of a life.
- **checkpoint**: the level 0 checkpoint at X 0747h is touched at 0:632, the player is then
  killed (F1) and respawns there.
- Cave transitions: attract and fe_attract (24 cave N records each, with F lines and pictures).
- Bonus and warp: warp_bonus. Expert mode: expert_new, fe_expert, boss08 and levels 08..0Fh.
- Random input: `--soak`. Each level's scenario keeps its start and pokes, and its key pattern is
  replaced by seeded random holds of 4..60 ticks. Lives are poked back to 9 every 400 ticks, and
  the run stops at the front end. The tracer runs the same generated scenario.

### Pictures

- **F lines** (`--frames`): the faithful picture at every T and N record, palette included.
  boss08 is compared up to 0:847 only (`FRAMES_UNTIL` in run_all.py): see "Ignores".
- **V lines** (`--pictures`): the reference writes a line whenever the picture it displays
  changes (sampled at every CRT frame from the latched CRTC start and pel pan). The native side
  writes one whenever a published scene renders to a different picture. `pictures.py` compares
  the two sequences, so it covers the startup screens, menu, mode/code screens, world map,
  fades, tally, game over, THEEND and the intro picture as well as gameplay.
- Latch rule (`--latch`): the reference can display a picture that the native side never
  publishes: a page caught before it is finished or flipped, or a state that lasts no time (a
  respawn page shown before the player is drawn on it). One picture present on one side only is
  accepted anywhere, two consecutive ones inside gameplay. The run_all summary counts these
  stretches. Every other difference fails.
- MODE and ENTER CODE screens: their loop (RunCallbackMapScreen) waits with
  WaitVerticalRetraceStart, which returns at once while the retrace is still on. With the fast VGA
  model the reference therefore runs several frames per retrace and its clock runs ahead of the
  native one there. These screens (native `ring=mode|code`) are compared against a tracer run
  with `--vga-bus` (`--ring-only`); everything else against the normal run (`--skip-ring`). This
  applies to fe_beginner, fe_expert and fe_code. fe_castle is not checked this way: over the CASTLE
  fades the bus-timed tracer's clock falls one frame behind. Its keyed exit from the second MODE
  screen therefore lands a frame apart, and that screen is checked by the other fe_ scenarios.

### Scroll and iris regression checks

`render_wide_screens` compares 3,617 pictures and their waits with eight visits recorded
at `30838a3`. The visits include both difficulty labels, all four arrows, both confirms,
all sixteen digits, ignored keys, wrong codes and their resets, acceptance and both
cancel keys. They also cover the full map scroll and both skip points. The same test
checks the 48 iris cuts. Each mask keeps the cuts from every second picture over a
frozen scene, and the sprites are drawn again on top.

`runtime_startup` and the app input tests check the paths into and out of the menus.
`tools/headless/run_all.py --frames` compares tick state and gameplay pictures with
the reconstruction, including the nested frames of `exit_tally` and `gameover`.
`--pictures` compares displayed pictures, including the iris, the map and the two
menu screens. It uses the original comparison rules documented above.

### Sound

- The audio commands (song and effect starts, with their source) are compared in every record of
  every scenario.
- PCM (`--pcm FILE` on both sides, `pcm.py`), block by block (168 bytes, about 20 ms):
  - fe_beginner and fe_expert: the whole stream from boot is byte-identical: 1732 blocks,
    PRESENTA, CODE.TRK, CARTE and the level 0 music with 13 effects. This holds against the
    tracer's Sound Blaster path and against its `--audio native` path.
  - fe_code: the fast-VGA ENTER CODE loop (see Pictures) counts its error-flash frames faster.
    The reference therefore changes songs about 15 ms early. With `--vga-bus` the command times
    agree within about 1 ms.
  - fe_castle: 6 single-block differences. The reference starts each song with a CPU-time offset
    of about 0.84 ms against the music timer.
  - fe_attract: 71 differing stretches, from a clock offset of about 70 ms that the reference's
    load time builds up.
  - The `A` lines (`--pcm-hash`) are keyed by the record in which a block is taken. The two
    sides take blocks at different points of a tick, so the raw dump is the exact check.
  - `PRE2_DEBUG_AUDIO=1` prints every command and block with its time on both sides.

## Ignores (`tools/headless/run_all.py`)

- **All scenarios.**
  - `core.SlowTickCount` (the value at the end of a tick) and `life.FrameKeptPace`. These depend
    on the timing of the reference machine (verification/README.md, "Timing-dependent fields").
    `SlowTickCount@begin` is pinned and is still compared.
  - `misc.WanderStepX/Y`. These are tick scratch of UpdateFireflies and UpdateWanderingChild,
    written before they are read (STATE_MAP class T), and are not native state.
- **level0A, level0C, level0E, level0F.** `slot#0.raw` and `hash.slots`.
  - Cause: LevelStart's FFFFh fill of RenderSlots (unresolved.md M6) goes through a stale ES. In
    these runs that ES is DATA, so the slot bytes that ResetRenderSlots does not rewrite stay FFh.
  - The ES cannot be determined statically, so the native port omits the fill. The per-slot lines
    of the other slots are still compared.
- **gameover, giveup.** `hash.slots`, the owner/script fields of slots 11..22, the link field of
  slots 31..33, and vx/vy of slots 11..12.
  - Cause: the game-over screen makes records live without writing their bodies. The image keeps
    the ResetRenderSlots zeros there, and the typed references (SpawnerRef, CreatureScriptRef, the
    pool link) cannot hold them.
- **ending, ending_1993** (and a soak that reaches the ending). `input.InputLogCursor` and
  `hash.map`, in the last record (1:60) only (`--ignore-at`).
  - Cause: the tracer writes that record at the stop, when the front end starts, after THEEND and
    the intro picture. Their loads go to SceneHeapBase, over the level data, so the map hash covers
    picture bytes there; the native engine keeps pictures apart from the map. Their button
    waits are unpaced loops whose PollInputState calls fill the input log up to 7FCh at the speed
    of the machine's loop.
  - Every other field of that record, and every earlier record, is compared.
- **boss08, F lines from 0:848** (`FRAMES_UNTIL`; pictures `--until-key`). The state is compared
  to the end.
  - Cause: from 0:847 the camera's step-table read before VScrollStepTable (DEVIATIONS.md,
    "Stops") gives ScrollViewUp steps that leave FineScroll at F8h, E8h, ...
  - The original then sets the CRTC start that many rows into the page and displays VRAM outside
    the drawn page. The scene renderer does not hold that memory (DEVIATIONS.md, "Display with
    FineScroll of 16 or more").
- **Assist taps** (driver input, not an ignore). The tracer sends RETURN when no tick has started
  for 3 s. Its clock includes load time (30 ms per open, 10 us per byte) and VGA bus time, which
  the native engine does not model.
  - With `--ref`, the tool replays the tap at the record where the reference first shows
    LastScanCode 1Ch or 9Ch, just before that record.
  - When the reference runs the ending, its THEEND and intro button waits come after its last
    record that can pin anything. After the native side has written all but that record, it taps
    on its own clock.
  - Without `--ref`, it uses the time rule on a clock that adds the load times and has service
    points only in frame and poll waits.
- **Timing `fast`** (scenario directive). The tracer's fast-load and fast-VGA model takes no
  time for loads and display-memory access, which is the native clock. The front-end and ending
  scenarios use it, or the reference's load times would move every keyed time.

## Soak

`--soak 3000 --seed 1` used to differ in level09 from T 0:731 on (`hash.slots`). A pool particle
thrown above the map top (y FFEFh) makes a side probe at map cell FD10h. The 16-bit offset wraps
there to the end of the level segment, past the backdrop. In the original that memory holds what
the decoder, earlier loads and the sound card left; here it is empty (DEVIATIONS.md, "Cells above
the map"). The soak now runs the reference with `--empty-above-map`, which keeps that memory empty
too: it removes the cause instead of hiding the effect, and the level compares equal.

## Generated scenarios

The scenarios above are long and few. `verification/behaviour` makes 11,622 short ones from
what the levels contain: every item, creature, platform, secret, passage and rising block, met in
the ways the rules tell apart, plus the hero's input transitions, flight, the fights, every way to
lose a life or leave a level, and random places with random keys. Its README describes the tools.

- **The sweep** (`discover.py`) compares everything on both engines: state, pictures, sound commands.
  All equal, in about 40 minutes; three of them are the documented case below.
- **The corpus** (`tests/behaviour/corpus`) is 528 of them, chosen so that each behaviour seen
  in the sweep is shown twice. It holds gameplay facts recorded from the reference only.
  `ctest -L behaviour` replays them without the reference, in a few seconds.
- **The floppy release's level files** (levels 3, 4, 7 and 0Dh, the four that differ): 462 scenarios
  compare equal between the two engines, apart from one documented case.

What is covered, what is not, and what was found: docs/BEHAVIOUR_COVERAGE.md.

Differences the sweep leaves out, each with its cause in `engines.py`: the records the original
leaves dirty on the game-over screen, pictures while the colours of a dark zone fade (the reference
hashes them between the colour step and the page flip that follows at once, a moment no player
sees), and pictures with a FineScroll outside 0..15. One documented deviation is
counted as `known`: the walk through the null animation pointer (DEVIATIONS.md).

## Widescreen margins

Two ctests check the widescreen margin capture (docs/WIDESCREEN.md):

- `headless_margin_state_independent` runs 21 scenarios with each margin mode (`none`,
  `terrain`, `all`) and requires identical full traces, F lines and PCM hashes.
- `margin_probe_all_levels` measures pop-in, duplicates, handoff continuity, region-forbidden
  content and the reappearance of collected objects over scripted runs of every level.

The reconstruction's allowlist (sleeping directional terrain only) is kept as the
`SleepingTerrain` mode. It serves as the probe's "before".

## Defects found and fixed by this verification

- `render/present_effects.cpp`: trailing margin-only sprites were counted for the dots'
  before-sprite order (F lines).
- `render/faithful.cpp`: the linear front-tile address did not wrap (F lines).
- `runtime/screens_frontend.cpp`, `runtime/screens_gameover.cpp`: frame pacing of the intro and
  game-over screens now waits on the sound-timer ticks as the original does (pictures, audio).
- `runtime/present_frame.cpp`: the scene carried the requested level, not the loaded one
  (pictures across a level change).
- `runtime/play_program.cpp`: the direct start left FadeEntryCount at 0. The front end always
  sets it to A0h (ShowMode13PictureFadeIn(0A0h, 0) in RunFrontEnd), so the world-map and
  level-exit fades ran in no time (exit_tally pictures, logical time).
- `game/camera.cpp`: a negative step-table distance (expert level 8 boss, 0:847) stopped the
  program. The original reads the bytes before VScrollStepTable (VScrollDirtyStepPtr, a zero word,
  FrameHotX/FrameHotY), and these are now modelled. boss08 then compares equal for all 900 ticks.
- Tool: `tools/headless/ds_image.cpp` mapped the player's past-the-null animation pointer
  wrongly (found by the level05 soak).
- Tools, found by the generated scenarios: after a cave passage the native trace no longer recorded
  the rope dots (`main.cpp`); the slots of the level 5 fight's falling
  leaves were given a platform link they do not have (`ds_image.cpp`); the slow clock was not pinned
  in a last tick cut off inside its sequence (`main.cpp`); and a RETURN pressed by the tracer in the
  last moment of a tally was held until the next level's first tick, where the tracer releases it
  during the map (`main.cpp`). None was a fault of the game.

## The true widescreen simulation

The optional widescreen simulation (`docs/WIDESCREEN_SIMULATION.md`) has no reference: recon's
variant is native, so there is no reference trace for it. The CTests `wide_sim_480`,
`wide_sim_640`, `wide_pools`, `wide_geometry`, `wide_regions`, `wide_progression_480` and
`wide_progression_640` check what can be checked without one:

- determinism (each run twice, equal hashes)
- the latch
- region and camera bounds
- unique sprite ids
- sprites inside the view
- pool capacities and safe exhaustion
- level progression, bosses, the game over and the ending

The runs above are all classic. They stay as they are and prove that the default is unchanged.

## Not covered

- Level-segment bytes past the backdrop (see "Soak"), and the VRAM word that LoadLevel pops to
  +2875h.
- The null animation walk past its first step: it is a deviation (DEVIATIONS.md).
- The level 9 soak difference above, and any other memory-image dependence that random input
  may reach with other seeds; only seed 1 at 3000 ticks per level was run.
- PCM equality is exact only for the boot-to-level streams of fe_beginner and fe_expert; the other
  streams differ by the reference's clock offsets described under "Sound".
- The CASTLE path's second MODE screen against the bus-timed reference (see Pictures).
- Machine-dependent values (DEVIATIONS.md) other than the clock year: CPU class, password seed
  and sound device are compared only at their reference values.
