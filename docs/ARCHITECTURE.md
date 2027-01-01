# Architecture

Prehistorik 2 Definitive is the original game's logic, kept exact, written as an ordinary
native program. What the game does (its rules, constants, integer results, update order and
quirks) comes from the matching reconstruction (`pre2_recon`); how the engine does it is its own,
and the machine the original ran on does not exist here.
There is no DOS memory image, no segment or register model, no hardware emulation and no
original executable at run time.

This file is the contract every part of the code follows. Read it before changing anything.

## Sources of truth

| What | Where | Role |
|---|---|---|
| `pre2_recon` at commit `314aa21537ec5cef08722405405d7ef663025fdd` | sibling checkout (`PRE2_RECON_DIR`, default `../pre2_recon`) | the authority |
| `src/*.ASM`, `include/RECORDS.INC` | recon | the original program: wins over everything |
| `c/*.c` | recon | the verified C translation: the executable form of the algorithms |
| `docs/specification/*` | recon | the behavioural specification: what each routine means |
| `native/*`, `host/*` | recon | native codecs, renderer, audio engine, presenter: reuse |
| `external/refs/pre2_port`, `external/refs/blues` | local clones, not committed | hypotheses and presentation ideas only; never gameplay rules |

If the specification and the ASM disagree, the ASM wins. A recovered fact is never changed to
make something look or feel right: a discrepancy is resolved by reading the source routine.

## Layers

The table lists dependencies within the game. The linked Definitive Engine library
and optional SDL services are described below.

| Directory | Namespace | What it is | Needs |
|---|---|---|---|
| `core` | `pre2` | fixed-width integer helpers, logical time, small utilities | the standard library |
| `assets` | `pre2::assets` | the original file formats decoded into typed data: SQZ codecs, pictures, palettes, fonts, sprites, tiles, levels, music, samples; `AssetStore` reads a user-supplied game folder | `core` |
| `game` | `pre2` | the game: `GameState`, the embedded tables as typed constants, every simulation routine, the per-tick presentation output (`Scene`) and audio commands. No I/O, no clock, no floating point | `assets` |
| `audio` | `pre2::audio` | the original tracker and mixer driven by audio commands; produces 8403 Hz PCM blocks on logical time. The enhanced engine beside it: the same sequencer, a float stereo mixer at the device rate; it reads copies of the same commands (with a stereo position for effects) | `assets` |
| `runtime` | `pre2` | `Game`: the logical clocks and the complete lifecycle as explicit state machines (start-up screens, front end, map, level play and its nested sequences, game over, ending); the input log and demo; replays | `game`, `audio` |
| `render` | `pre2::render` | faithful software renderer: `Scene` + assets -> 320x200 indexed frame + palette; the enhanced presenter (interpolation, widescreen, smooth transitions, smooth palette fades) | `game`, `assets` |
| `app` | `pre2::app` | `GameSession` (the assets, the `Game`, the presenter and the audio queue of one run), settings and their file, the settings overlay and pause dialog, the level select and the progress file it reads (levels are started by key events typed into the game's own code screen; the game never reads the file), touch-control and gamepad models, the display layout. No SDL | all of the above |
| `platform` | `pre2::platform` | everything that calls SDL3: window, presentation, input devices, audio output, user folders | `app` |
| `shell` | - | the program: options, start-up, the main loop | `platform` |
| `tools/` (top level) | - | headless runner, trace dumper, table generator, asset checks | all but `platform`, `shell` |
| `verification/` (top level) | - | the offline oracle: builds the recon C reference and compares traces. Never linked into the game | recon |

Rules:
- `game` and `runtime` never include SDL, a renderer header, a file API or a real-time clock.
- `render` and `audio` consume simulation output. They never write `GameState`.
- `verification/` and `tests/` may depend on anything; nothing depends on them.
- Includes are written from the `src` root: `#include "game/state.hpp"`.

## Definitive Engine boundaries

- `assets` decodes the game's files. Indexed bitmaps, tile storage, palette expansion
  and colour blending use engine primitives. Sprite offsets, the original byte windows,
  palette indices, visibility and foreground masks remain game data.
- `render::Presenter` uses `def::FrameHistory<Scene, LogicalTime>` and the engine
  motion sampler. Prehistorik chooses which sprites correspond, when to predict,
  how to handle camera jumps and which animation phase to draw. Replacing terrain
  changes the texture density only. The faithful indexed output remains available
  for comparison even with enhancements selected.
- Enhanced and widescreen gameplay borrow the decoded sprite pixels directly.
  `def::stamp_sprite` handles transparency, mirror, silhouette ink and clipping.
  The game accounts for mirrored row padding and preserves the high bits of
  coverage probes. A clipped flash can read beyond the intended mask, even
  when a sprite ends exactly on the last byte column. That case and wrapped
  frame sources still go through `draw_sprite`. Faithful rendering uses the
  original byte passes throughout. HUD glyphs and transitions retain their
  original source rules.
- `app` owns the two audio timelines, tracker events and effect positions. The engine
  supplies stereo gain calculations, queue control and the SDL output stream. Audio
  startup is accounted for before the host advances gameplay. A device queue is
  measured in sample frames and excludes latency after SDL consumes those frames.
- `shell/app_loop.cpp` uses `def::run_host` for pacing and diagnostics. The game
  retains its logical clocks, pause rules, input sampling and replay decisions.
  The platform adapter maps lifecycle, keyboard, controller and touchscreen events.
  The engine owns gamepad handles, enumeration, physical edges and hysteresis.
  Prehistorik keeps four player slots, device labels and its direction and button
  events. Focus loss and removal drain the corresponding held controls in order.
  Display sizes cross this boundary in output pixels.
  The app retains the two binding slots, menu pages, touch layout and level selector.
  The engine reads bounded text and replaces files via a temporary file (see the console
  exceptions in [Platforms](PLATFORMS.md)). The app owns the JSON
  schema, migration rules and existing application-specific storage paths.
- On consoles and with `--handheld`, the application presents the initial scene
  at logical time zero before starting the real-time loop. This keeps first-use GPU
  work from emptying the initial audio queue. Frame-limited runs and fixed-step
  captures still present exactly their requested frames.
- The display adapter places one opaque picture, then the UI. The default UI uses
  the public bitmap font. A font build emits commands for output-resolution drawing.
  An HD sheet never changes input coordinates or collision geometry.

For one process, set `DEF_REPORT` to a JSON output path or `PRE2_AUDIO_TRACE` to a
CSV path. Use distinct files for concurrent runs. With the optional font build,
`DEF_DEBUG=1` shows the timing bar. The engine's `tools/audio_report.py --rate HZ FILE`
uses the device rate printed by the application.

### Ownership after the second extraction

| Area | Shared now | Game responsibility and next boundary |
|---|---|---|
| Application | `run_host`, display, lifecycle, pacing, diagnostics and stream lifetime | Startup, data search, settings effects, pause, replay and logical clocks stay in the shell. `shell/selftest.cpp` owns scripted input, black-frame diagnostics and an independent window compositor. |
| UI | `Canvas8` emits straight-alpha pixels with the borrowed 8x8 font, or only drawing commands for the optional scalable backend | `app/host_ui.cpp` lays out touch controls and hints. Content, glyphs, passwords, cheat sequences, progress and layout policies stay here. The engine versions the published `UiLayer` and caches its SDL bitmap texture via `BitmapOverlay`, now also used by Aladdin. |
| Input | SDL device slots, held keys, stick and trigger threshold evaluation, pointer classification and window normalization | Preserve physical key identity, negative-before-positive ordering, the two release thresholds and source arbitration in `Host`. A connected pad alone must not replace touch prompts. Revisit shared source selection only with matching menu and capture rules. |
| Audio | `AudioQueue::write` applies padding and silent cuts, maps mono/stereo to output lanes and counts emitted frames, even for standby playback | `AudioPipe` owns block overlap and resampling. `EnhancedPipe` owns logical coverage and event submission. The session owns mixer selection and crossfade. A producer can skip standby work only inside the controller's budget and must retain the boundary sample. |
| Artwork | Bounded indexed BMP decoding, grid validation, palette lookup and tile expansion | The shell probes names. Only the displayed level, chosen **after** delayed presentation, requests a file. One decoded file is cached. Changing levels or disabling HD evicts it. Failed candidates stop retrying until the source is reset. Explicit test sheets have separate lifetime and retain their last valid contents. First use is synchronous. |
| Display | `sdl::FramePresenter` owns texture reuse, projection, bitmap UI and inverse pointer mapping. `XrgbFrame` borrows the opaque picture. | Select pixel alignment, scene dimensions, HD density, command UI and swap here. CPU filters still require conversion. Software readback models the SDL nearest step in 16.16 fixed point. Logical window captures retain mathematical pixel centres. The indexed renderer never reads either result. |

### Moving from frames to objects

Dave's `src/scene.cpp` publishes stable objects and samples motion separately from its page data. Overkill's `src/game.cpp` and `src/live.cpp` sample actors and scrolling terrain at the same instant, with a separate HUD. Prehistorik already publishes an immutable game scene, but a draw-list index can change owners, foreground tiles can cover parts of a sprite, and look-ahead can choose a different scene from the live simulation.

1. Keep the faithful indexed renderer as an independent control. Start with a read-only export from the **selected** scene. Record layer, owner and generation, part identity, pose, anchor, palette variant, flash state and draw order. Separate attachment from ordering. Mark unknown ownership explicitly.
2. Start with the gorilla pose manifest in `tests/game/gorilla_pose_manifest_test.cpp`. Require coverage of authored part placements, including hidden parts and facing changes. Check masks, priority, camera cuts and palette cycles against exact indexed output before switching any layer. A missing observation is a reconstruction gap.
3. For an optional replacement, resolve whole object, clip, pose and part coverage before drawing. An accepted complete replacement suppresses all owned originals. If required coverage is missing, draw the original group atomically. Partial replacements must name the parts they replace. Keep independent hit effects and global fades separate.
4. Sample an artist's clip from game phase and synchronization points. Additional frames or model poses may interpolate between those points. Damage, contact, sound events, prediction and collision remain on the existing timeline. Defer a general scene graph, pack lifecycle and model runtime until an actual replacement exercises them.

## Build

CMake (3.20+), C++20, C11 for reused C. Each directory owns its `CMakeLists.txt`; the top-level
file only adds subdirectories and options. Targets: `pre2-core`, `pre2-assets`, `pre2-game`,
`pre2-audio`, `pre2-runtime`, `pre2-render`, `pre2-app`, `pre2` (the SDL3 program,
`PRE2_BUILD_APP`), `pre2-headless` and the other tools (`PRE2_BUILD_TOOLS`), tests
(`PRE2_BUILD_TESTS`, CTest). The shared static library and the SDL-free targets build with a C++20 toolchain
once the [pinned sources](BUILDING.md#definitive-engine) are available.

Warnings: `-Wall -Wextra -pedantic` (or `/W4`), clean. Console SDKs require extensions for POSIX names. No
`__int128`, no `std::format` (GCC 12 must build it). Signed overflow is never relied on:
wrapping arithmetic is done in unsigned types.

## The state

`game/state.hpp` defines `GameState`: the single authoritative state of the game, as named,
typed fields grouped by what they are and by lifetime (session, game, level, life). No other
object holds game state: no file-scope statics, no globals, no hidden caches that outlive a
call (scratch that the original keeps between calls is state and lives in `GameState`).

- Field names say what the value is in the game, in the words of `docs/GLOSSARY.md`. Many
  are still the reconstruction's labels in `snake_case` (`EnemyTransformTimer` ->
  `enemy_transform_timer`); `docs/STATE_MAP.md` maps every original label to its field, so a
  field may be renamed freely.
- A field's type says what it holds: signed quantities (positions, speeds, distances) are
  signed, bit sets and ids unsigned. Where the game depends on a 16-bit wrap or an 8-bit
  truncation, the width is kept and the operation that relies on it is named
  (docs/MODERNIZATION.md). Some fields are still stored in the original's unsigned width and
  converted at the point of use; that is being removed record by record.
- Positions are whole pixels (Y = bottom anchor); velocities are 1/16 pixel per frame
  (`pos += sar(vel, 4)`); tiles are 16x16.
- Original pointers become typed references: an index into the pool, table or script the
  pointer ranges over, with the original "none" sentinel kept as a named constant.
- Pool sizes, slot order, allocation order, iteration order and sentinel values are part of
  the game and are kept. Memory sharing that the game does not rely on is not reproduced;
  sharing it does rely on is implemented explicitly and commented.
- Reads past a table, wrong-segment reads and overflows documented in the specification are
  implemented as their documented effective behaviour, with a `// quirk:` comment naming the
  specification section. They are never reproduced by laying memory out like the original.

`game/tables/` holds the embedded tables of the original program as typed constants, generated
by `tools/gen_tables.py` from the reconstruction and committed, each with its provenance
(source label and offset). `docs/TABLE_MAP.md` maps every original table label to its constant.
The asset layer cannot depend on `game`, so the few program tables its decoders need (frame
sizes, palettes, per-level file data) are generated a second time into `assets/exe_tables.cpp`;
`tests/game/tables_agree_test.cpp` checks that the two agree.

## Simulation routines

Every simulation routine is a free function in namespace `pre2` named for what it does; its
leading comment says what it does in the game and may name the original routine once, for
cross-checking with the reconstruction:

```cpp
// Moves the thrown weapons (slots 2..5); a weapon not drawn last frame is gone.
// Original: UpdatePlayerProjectiles.
void update_player_projectiles(Sim& g);
```

`Sim` (`game/sim.hpp`) is what a routine may touch: `g.st` (the `GameState`), `g.assets` (the
immutable decoded data of the running game and level), `g.cfg` (the `GameConfig`) and `g.out`
(the outputs of the current step: audio commands, presentation records).

- Write the rule, not the machine: no register names, no instruction-by-instruction
  structure, no values carried in a variable only because a register held them. Flags become
  `bool` results; table dispatch becomes `switch` or a function table.
- Keep every observable result: the order of effects (random draws, sound commands, writes a
  later step reads), truncation, arithmetic shifts, wraps, saturation, unsigned compares. An
  intermediate computation may differ when its result is provably the same; the gate in
  docs/MODERNIZATION.md decides, not resemblance to the C translation.
- Do not fix, tune, simplify or generalise gameplay. A bug of the original is part of the
  game; mark it `// quirk:`.
- A routine never blocks, waits, sleeps or loops on input. Where the original waits in the
  middle of a routine (pause, credits, reveal, death bounce, exit sequence, screens), the
  routine is split at that point and the lifecycle (`runtime`) sequences the parts.
- No floating point, no I/O, no time, no randomness other than the game's own generators.

### Logical frame steps and scene recording

The original draws in the middle of the tick and some drawing routines write state the rules
read. Those effects stay in the simulation, at their original position, exactly once per
original call: the frame counter (`SpritePassCounter`), the drawn bit and the 320x176 sprite
window, blink and hurt countdowns, flash clearing, `UpdateHud`'s extra lives, `GridDirtyFlag`,
particle motion and freeing, fly and flake motion and their random draws, the wind script,
tile animation and level fades. The sprite step sets slot eligibility using the logical camera
and original cel metrics before recording that sprite. The frame flow awards lives before
recording the HUD. The tile summaries used by scrolling live in `GameState::tile_view`.

At those same points the simulation records what was shown into the `Scene` (`game/scene.hpp`):
the presentation output of the step. The scene is plain data (camera, shake, displayed tile
grid, sprites in draw order with stable identities, plotted points, HUD fields, palette and
fade state, transition state, or the state of a front-end screen). Input routing follows the
simulation's page switches and code-entry state. Rendering consumes the scene and has no write
access to the live rules. The optional exact run-ahead still forecasts on scratch state.

The runtime and presenter share the decoded levels. The presenter reuses the 320-column backdrop
directly. For wider views it prepares
one screen-fixed image per level, width and backdrop policy. The image stores palette indices,
so fades and palette cycling need no rebuild. The renderer copies the visible rows, then
composites clipped 16×16 tiles, including any saved patches with a different sampling origin.
It also reuses the HUD strip while its contents and layout stay the same. Both layers belong
to the presenter and are independent of simulation state.

## Lifecycle and time

`runtime/game.hpp` is the whole program as the caller sees it:

```cpp
class Game {
public:
    Game(const assets::AssetStore&, const GameConfig&, Options = {});
    void key_event(Key key, bool down);          // input, applied at the current logical time
    void advance(LogicalDuration dt);            // run the game for dt of logical time
    bool look_ahead(LogicalDuration limit, LookAhead&, on_screen) const;   // its next picture, before its time
    const GameState& state() const;
    const Scene& scene() const;                  // the newest presentation output
    std::vector<AudioBlock> take_audio();        // PCM produced during advance(), with start times
    std::vector<AudioEvent> take_audio_events(); // the audio commands with their instants and effect pan
                                                 // (Options::collect_audio_events; for the enhanced engine)
    std::vector<ScenePublication> take_scenes(); // every picture shown during advance(), with times
    bool quit_requested() const;
};
```

Logical time is exact (`core/logical_time.hpp`). Four clocks run on it, with the periods of the
reference (Sound Blaster) configuration, derived from the original divisors:

| Clock | Period | Rate |
|---|---|---|
| timer tick T | 16384 / 1193182 s | 72.8261 Hz |
| gameplay frame | 3 T (the `WaitSoundTicks` rule, no catch-up) | 24.2754 Hz |
| slow tick | 4 T, free-running | 18.2065 Hz |
| display retrace R | 359200 / 25175000 s | 70.0863 Hz |
| audio block B | 168 * 119 us | 50.0200 Hz |

The lifecycle is a hierarchy of explicit state machines (`runtime/`): plain structs with a
phase and counters and a `step` function that does one iteration of the original loop and says
how the next iteration is paced (`Pace`): at once, on the next gameplay frame, on the next
retrace, or on the next turn of an unpaced wait. There are no coroutines, fibers, threads or
blocking loops; the caller's `advance` is the only thing that moves time. Each loop of the
original stays in its own clock domain (timing.md section 7).

Presentation frequency never determines gameplay speed; the audio device never drives the
clock; a run is a function of its configuration and its input schedule.

Run-ahead. The whole program is a value (the state, the step's output, the clocks), so
`Game::look_ahead` can run a copy of it on to the next picture and leave the game alone. With the
setting `run_ahead` the presenter uses that picture as the later end of the interval it draws, in
place of delaying the presentation by a gameplay frame (docs/CONTROLS.md). The simulation knows
nothing of it. Whatever is added to a run must stay part of that value.

Audio paths. `GameSession` feeds the device from one of two paths, chosen by the `audio` setting
and changeable during play. The original's mixer runs inside `Game` and its blocks go through
`AudioPipe`; the same commands, stamped with the logical instant they were emitted at and, for
sound effects, a pan (the source's x on the 320-pixel screen, minus the camera's left edge unless
the source is in screen space, mapped to -1..+1), go to `EnhancedPipe`, which renders them with
`audio::EnhancedEngine` up to the game's current time. Both pipes consume every event all the
time and keep the device queue near 60 ms with the same law (bounded rate trim, silence only at
silent junctions, a one-second clear); switching crossfades 30 ms. Neither path can influence the
simulation or its clock; pausing the game (logical time standing still) produces no audio.

While enhanced audio plays alone, the original pipe can advance its resampler by the exact
number of discarded frames and compute only the final sample for the next junction. It keeps
the input history and drift controller running. Crossfades, active output filters, gain ramps
and queue corrections that require individual samples use the full resampler.

### Palette fades

Every change of the DAC the simulation makes is published as a new `Scene::palette`; a fade is a
series of such states, one per step of the original's loop. The faithful presentation shows each
state until the next one. `Scene::palette_change` says how a state was reached from the one
before: `Fade` (only steps of a fade that continues the earlier state) or `Cut` (anything else).
It is presentation information: the DAC writers of the simulation raise `StepOutput::palette_cut`
when they write instantaneously (mode set, palette load, DAC cleared before a picture, fades
disabled, and the first step of a `StepPaletteFade` that does not start from the state it steps
away from), and `Game::collect_scene` turns that into the flag of the collected scene (a palette
load and a fade step in the same instant make a cut). Nothing in the simulation reads it.

With `smooth_fades` (`PresenterSettings`, setting "Smooth palette fades") the presenter blends
two consecutive pictures whenever the later one is a `Fade`, the palettes differ, both scenes are
of one kind and level, and the video output is on in both (the blank gate is a cut). Every
entry is interpolated in floating point between the exact colours of the two endpoints (8-bit
expansion of the 6-bit DAC values) and rounded once, over the logical interval between the two
publications; an entry that does not change does not move, and at a publication's own instant
the colours are exactly the faithful ones. The blend is independent of the indexed image: a step
that also changes the picture (gameplay frames, a map scroll step, the PRESENT logo) keeps the
image the other settings give (stepped, interpolated, iris, wipe) and only the colours are
continuous. A longer interval than one `kPresentationDelay` blends over its last
`kPresentationDelay` only (the destination is only known that long before its instant, and the
presentation never shows ahead of what has been published). Smooth fades apply the same
presentation delay as the other interpolating settings, so a fade ends at its original instant
plus that delay, exactly when the stepped palette would have reached its final state.
A cut is held until its own instant. The blend is a function of the logical time only, so the
rendering rate does not matter; `Presenter::reset` and out-of-order pushes drop the history
like everywhere else.

The retrace-paced fades (fade in, fade out, the PRESENT morph) publish after every retrace wait;
fades over 160 or 255 entries touch 32 entries per retrace, so each publication changes one
group and every entry's own period is the pass (5 to 9 retraces), longer than the presentation
delay. Blending two consecutive pictures would move an entry only during the last retrace
before its change, a staircase of its own. So the fade routines also publish a look-ahead,
`Scene::palette_ahead` (`PaletteAhead`): for each entry the fade will still change, its colour
at its next change and how many retraces after the publication that change is published, and
the time of the first of them (`Game::collect_scene` adds it: the next retrace). It is computed
by the same rules the routines run, from their current state, and nothing in the simulation reads
it. A scene that carries one is presented per entry: an entry that changes again moves linearly
from the instant of its last change (found in the presenter's history, or the first record that
expects the change when the fade has only just begun) to the instant of its next one, exact at
both and rounded once; entries that do not change again stay put, and the picture at a step
instant is faithful for every entry that steps there. No extra delay is needed: the next change
is known from the same publication, so the fade ends at its original last instant plus
`kPresentationDelay`. The ramp also continues into a following cut, which then replaces it at
its own instant. With the option for fades off the snap is a cut and carries no look-ahead.
Fades whose step is at most one delay (the gameplay light fades) keep the pair blend above.

Inventory of the palette-changing sequences (R = retrace, 14.27 ms; F = gameplay frame, 41.19 ms;
"count" = FadeEntryCount, the entries a fade pass touches; a pass changes each component by 2
(fade in, morph) or 4 (fade out)). Fade = smoothed with the setting; Cut = instantaneous, stays
so. All reachable sequences were run against the real game (`tests/render/fade_test.cpp`).

| Sequence | Published by | Steps and period | Entries | Target | |
|---|---|---|---|---|---|
| Start-up: black DAC, TITUS mode set | `bios_mode_set`, DAC cleared | once | all | black / BIOS DAC | Cut |
| TITUS fade-in | `fade_in_passes`, count 10h | 30 steps, 1 R | 0..15 | TITUS palette | Fade |
| TITUS fade-out (after a 70 R hold) | `FadeOutPaletteToBlack`, count 10h | 15 steps, 1 R | 0..15 | black | Fade |
| PRESENT fade-in | `fade_in_passes`, count FFh | 241 steps, 1 R (32 entries per R, 8 R per pass) | 1..254 | PRESENT palette | Fade |
| PRESENT logo strip over the picture | `ShowPresentTitle` | image change, palette unchanged | none | - | Cut (image) |
| PRESENT palette morph | `ShowPresentTitle` loc_90DE | about 30 passes of 3..6 steps, 1 R per step (52h components = 27 entries), gaps up to 8 R | 48..255 | morph palette | Fade |
| Fade-out after PRESENT | `FadeOutPaletteToBlack`, count FFh | 102 steps, 1 R (gaps up to 5 R) | 1..254 | black | Fade |
| MENU picture fade-in | `fade_in_passes`, count A0h | 155 steps, 1 R (5 groups per pass) | 1..159 | MENU palette | Fade |
| Menu idle timeout fade-out | `FadeOutPaletteToBlack`, count A0h | 80 steps, 1 R | 1..159 | black | Fade |
| MENU2 picture (planar) fade-in | `fade_in_passes`, stale count A0h | 30 steps, 1 R | 1..15 | MENU2 palette | Fade |
| Intro scene exit fade, then the demo's start fade | `FadeOutPaletteToBlack` | 15 steps (8..14 ms) and 32 steps (1 R) | 1..15, 1..63 | black | Fade |
| Mode / code screens, world map: palette load | `set_dac_block_0_15` | once | 0..15 | screen palette | Cut |
| Mode / code screens, world map: exit fade | `FadeOutPaletteToBlack`, count A0h | 32 steps, 1 R | 0..63 | black | Fade |
| Mode set of a level / screen (BIOS DAC, video gate) | `set_level_video_mode`, `bios_mode_set` | once | 0..63 | BIOS DAC | Cut |
| Level entry, checkpoint respawn, cave | `SetLevelPalette` | once | 0..15 | level palette | Cut |
| Lights off in play (effect B5h) | `StepPaletteFade` once per frame | up to 56 steps, 1 F | 1..15 (one DAC unit per step) | dark palette | Fade |
| Lights on in play (effect B4h) | `StepPaletteFade` | up to 56 steps, 1 F | 1..15 | level palette | Fade |
| A lights-on that interrupts a fade or starts from the level palette | first `StepPaletteFade` step | once | 1..15 | step 1 of the fade | Cut, then Fade |
| Exit from a level whose lights are off | `StepPaletteFade` inside RunIrisClose | per iris frame (1 R) | 1..15 | level palette | Fade |
| Iris, tally, column reveal, staggered wipe, death bounce | no palette change | - | - | - | - |
| Hits, flashes, weather, bosses, level 9 | white-silhouette sprite passes and tiles, no DAC write | - | - | - | - |
| Game over screen | `set_dac_block_0_15` | once | 0..15 | game over palette | Cut |
| Game over fade-out | `FadeOutPaletteToBlack`, count A0h | 32 steps, 1 R | 1..63 | black | Fade |
| Keyed intro picture (640x480) | `bios_mode_set` 12h + 16 greys | once | 0..15 | grey ramp | Cut |
| Late-year credits page, credits page | `set_dac_block_0_15`, `set_level_palette` | once | 0..15 | startup / level palette | Cut |
| THEEND (ending) fade-in | `fade_in_passes`, count 10h | 28 steps, 1 R | 1..15 | THEEND palette | Fade |
| THEEND fade-out | `FadeOutPaletteToBlack`, count 10h | 14 steps, 1 R | 1..15 | black | Fade |
| CASTLE picture fade-in (levels 8 and 9, beginner) | `fade_in_passes`, count FFh | 248 steps, 1 R | 1..254 | CASTLE palette | Fade |
| `GameConfig::fades == false` | fade-in writes 160 entries at once; fade-out does not run | once | 0..159 | picture palette | Cut |

The PRESENT morph is not governed by `fades`, so it still runs with fades disabled and is
smoothed like the others; with fades disabled every other picture fade is a cut and stays one.

## Fidelity

- The faithful configuration is the default and is the declared reference (the `GameConfig`
  defaults): Sound Blaster timing, the M1..M9 and D1 policies of the specification's
  `unresolved.md`.
- Anything that changes what the simulation does (the trap bug fix) is a named option in
  `GameConfig`, off by default, and excluded from lockstep comparison.
- Where the original's behaviour depends on the contents of DOS memory that this program does
  not have, the difference is written down in `docs/DEVIATIONS.md`. A difference that is not
  listed there is a defect.
- Presentation enhancements (interpolation, run-ahead, widescreen margins, smooth
  transitions, smooth palette fades, filters, volume) live in `render`, `app` and `platform` and cannot reach the
  simulation. The one exception is the widescreen margin capture: it reads the state at the
  end of DrawSpriteObjects and appends `margin_only` sprites to the published scene
  (docs/WIDESCREEN.md).
- The responsive controls (docs/CONTROLS.md) are a run input as well: `game/controls.hpp` shapes the
  six inputs of the hero's poll and nothing else, never in a demo. The program's settings turn them
  on; `Game::Options` leaves them off.
- The camera is the simulation's. The optional modern camera (docs/CAMERA.md) is a rule of the
  game in `game`, requested as a run input and off by default; the presenter has no camera of
  its own and shows the published one.
- The one exception is the optional true widescreen simulation (`docs/WIDESCREEN_SIMULATION.md`).
  It changes the game and is off by default. It is a run input (`Game::request_wide_simulation`)
  latched at level start, not a second simulation. Every geometry-dependent rule reads
  `GameState::view` (`game/view.hpp`), and the grown pools are reached through `game/pools.hpp`.
  At 320 both are the original constants and capacities. `ViewState` is the simulation's one
  profile: a rule that differs between the modes reads its active window (`geo`) or asks it
  (`pools_grow()`, `has_region()`, `summaries_from_map()`, `modern_camera()`); only view.cpp and
  pools.cpp read the mode flags themselves.
- Where the original reads past a table into its neighbouring data, the read is one named,
  bounded function in `game/original_layout.hpp`, whose comment says what lies there and when
  it is reached; that header also lists the layout dependencies kept beside their subsystem.

## Provenance and comments

Comments explain the game: the rule, the invariant, the edge case, why a number is what it
is. A routine's leading comment may name the original routine once (`Original:
UpdateBossFight.`); a quirk names the specification section. Comments do not narrate
instructions or the port and do not repeat the code. Original addresses (`cs:6F6A`, `ds:78C6`,
`loc_5D83`) appear in `docs/ROUTINE_MAP.md`, `docs/STATE_MAP.md`, `docs/TABLE_MAP.md`, `tools/`
and `verification/`, and in code only where the address itself is the data being modelled.

## Verification

Confidence comes from comparison with the original, not from resemblance to it.
`verification/` builds the recon C reference headlessly and dumps a semantic trace per
gameplay tick (player, sprites, pools, generators, camera, score, progression, audio commands)
for a scripted input schedule; `pre2-headless --trace` dumps the same from `GameState`; a
difference is investigated by reading the source routine, never tuned away.
`docs/VERIFICATION.md` records what was compared and what was not; `docs/BEHAVIOUR_COVERAGE.md`
says it by behaviour. `tests/behaviour` replays recorded facts of the original without the oracle:
it names creatures, items and states, not records, so the engine's structure may change under it.
