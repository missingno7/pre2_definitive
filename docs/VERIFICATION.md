# Verification against the reference

The native engine is compared tick by tick with the verified C reconstruction
(`pre2_recon`) through the semantic traces of `verification/TRACE.md`.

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
    python tools/headless/run_all.py                        # state, 35 scenarios, about 4 minutes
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

All 35 scenarios compare equal in the brief state comparison, with `--frames` (F line of every
record) and with `--pictures`. The 23 original scenarios also compare equal at full level.
Several were compared with `--nested-full` (every section on every nested frame): respawn,
exit_tally, warp_bonus, gameover, level05 and level09. No UnreachableQuirk trap fired in any
scenario.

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
| | | checkpoint | 965 |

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
- The rope overflow and the null animation walk past its first step (DEVIATIONS.md): no scenario
  reaches them.
- The level 9 soak difference above, and any other memory-image dependence that random input
  may reach with other seeds; only seed 1 at 3000 ticks per level was run.
- PCM equality is exact only for the boot-to-level streams of fe_beginner and fe_expert; the other
  streams differ by the reference's clock offsets described under "Sound".
- The CASTLE path's second MODE screen against the bus-timed reference (see Pictures).
- Machine-dependent values (DEVIATIONS.md) other than the clock year: CPU class, password seed
  and sound device are compared only at their reference values.
