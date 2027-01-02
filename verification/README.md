# verification: the reference tracer (offline oracle)

`pre2-ref-trace` runs the reconstruction's verified C translation of the game (`pre2_recon`
`c/*.c`) headlessly on the recon's logical machine (`native/*.c`). It feeds the game
scripted input and writes a per-gameplay-tick semantic trace (format: [TRACE.md](TRACE.md)).

The native C++20 engine writes the same trace from its own state for the same scenario.
`compare.py` then reports the first tick at which the two traces diverge.

Contents of this directory:
- `CMakeLists.txt`: builds `pre2-ref-trace` and the `ref-traces` target.
- `ref_trace.c`: hooks, front-end driver, input, markers and `main`.
- `ref_dump.c`: sections, symbolic pointers and hashes.
- `ref_scenario.c`: the scenario parser.
- `compare.py`: the trace comparator.
- `scenarios/*.scn`: the starter scenarios.

Nothing in `src/` depends on this directory, and this directory links nothing from `src/`.

## Build and run

Requirements:
- GCC or Clang with GNU ld. The hooks use `--wrap`, so MSVC is rejected at configure time.
- A `pre2_recon` checkout whose `build/host/image_data.c` has been generated. To generate it,
  run `python tools/hostbuild.py` in the recon checkout.

```sh
export PRE2_GAME_DATA=<folder with the game files> PRE2_RECON_DIR=<checkout of pre2_recon>
cmake -S . -B build/verification -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DPRE2_BUILD_APP=OFF -DPRE2_BUILD_TESTS=OFF \
      -DPRE2_BUILD_VERIFICATION=ON -DPRE2_RECON_DIR="$PRE2_RECON_DIR"
cmake --build build/verification                      # builds pre2-ref-trace
cmake --build build/verification --target ref-traces  # writes build/verification/traces/<scenario>.trace
```

The game files come from `PRE2_REF_ASSETS`. It defaults to `PRE2_GAME_DATA`, and otherwise to
`<recon>/assets`.

Usage:

```
pre2-ref-trace --assets DIR --scenario FILE [--out FILE]
    [--trace-level brief|full]     brief (default): groups are hashed only; full: group lines printed
    [--nested-full]                N records also carry life/prog/misc and group lines
    [--full-from SEG:TICK]         brief until SEG:TICK, full from there on
    [--dump-tick SEG:TICK]         D record: everything + flake table + map rows + KeyDownTable
    [--frames]                     F line per tick (frame hash)
    [--ppm-dir DIR --ppm-ticks SEG:TICK,...|all]   PPM images of those ticks (implies --frames)
    [--pcm FILE] [--pcm-hash]      raw PCM dump / A line per mixer block
    [--audio sb|native]            SB reference device model (default) or the native mixer
    [--fast-load] [--fast-vga]     non-reference timing (see "Load-time model")
    [--vga-bus]                    keep the VGA bus time even under `timing fast`
    [--empty-above-map]            cells above the map's top row read as empty (docs/DEVIATIONS.md)
    [--pictures]                   V lines: the picture sequence at every displayed CRT frame
    [--vga-check]                  model video memory and report where the compositor differs
```

The environment variable `PRE2_DEBUG_AUDIO` prints every audio command and PCM block with its
logical time on stderr (pre2-headless does the same).

`stderr` gets a one-line summary: ticks, segments, logical seconds, timer ticks and audio
blocks. A 600-tick brief trace is about 2 MB and takes about 0.5 to 0.8 s to produce.

Comparing two traces:

```sh
python verification/compare.py REFERENCE.trace CANDIDATE.trace [--context N] [--max-diffs K]
    [--ignore FIELD|SECTION.FIELD|glob]... [--ignore-section GLOB]...
    [--frontend-tolerant] [--strict] [--frames] [--frames-until SEG:TICK] [--pcm] [--no-nested]
    [--ignore-at SEG:TICK=FIELD]...
```

Exit status is 0 for equal, 1 for different and 2 for an error.

compare.py compares the following records:
- T, P and N records.
- The gameplay L markers: levelstart, sequence, levelend, respawn, poke and frontend-poke.

compare.py treats group lines and hashes as follows:
- Group lines are compared only when both traces print them.
- The `hash` line is always compared.

Typical workflow for finding a divergence:
1. Run compare.py on the two brief traces.
2. The first divergence is often a `hash.<group>` field. Re-run both sides with
   `--full-from <seg:tick a few ticks earlier>`.
3. Compare again to see the record and field that differ.

## Scenario files

A scenario file is plain text. `#` starts a comment.

```
name <id>
start new beginner|expert        # front end: '1' (mode select), Right until the mode matches, RETURN
start code <0..9> beginner|expert  # front end: '2' (ENTER CODE), types the level code
start poke <0..15> beginner|expert # front end like `new`; then CurrentLevel/ExpertMode are written
                                   # when RunFrontEnd returns (marker frontend-poke)
start demo                       # waits on the menu until the attract demo runs
start keys                       # no driver and no assist: only the scenario's `key` events
timing fast|period               # fast: --fast-load --fast-vga (the native engine's clock)
key <ms> <key> [tap|down|up]     # a key event at logical time ms from boot (tap: up 100 ms later)
date Y M D                       # DOS date (default 1995 6 1; the attract demo needs a date like it)
max-ticks N                      # total gameplay ticks over all segments (0 = no limit)
max-segments N                   # stop at the start of segment N
max-seconds S                    # logical-time safety limit (default 900)
pause-ms MS                      # how long the pause key script stays paused (default 500)
stop-at-frontend yes|no          # stop when the game returns to the front end (default yes)
hold <seg|*> <range>[/<period>:<a>-<b>] <key>...
                                 # range: * | A-B | A- | A ; with /P:a-b only ticks where tick%P is in a..b
poke <seg> <tick> <Label>[:b|:w|:d]=<hex> ...
                                 # written at tick begin of seg:tick; width defaults to the ASM declaration
```

Key names:

| Name | Scan code |
|---|---|
| `left` | 4B |
| `right` | 4D |
| `up` | 48 |
| `down` | 50 |
| `fire` / `space` | 39 |
| `enter` | 1C |
| `look` | 4C |
| `p` / `pause` | 19 |
| `f1` | 3B |
| `f2` | 3C |
| `f3` | 3D |
| `f4` | 3E |
| `ctrl` | 1D |
| `alt` | 38 |
| `w` | 11 |
| `e` | 12 |
| `sc:XX` | any code 02..7F |

ESC is not allowed.

[TRACE.md](TRACE.md), "Input model", describes exactly how the schedule reaches the game.

The level codes for ENTER CODE are those of the reference machine profile (seed 0020h, CPU
class 3):

| Mode | Levels 0..9 |
|---|---|
| Beginner | A305 A205 A105 A005 A705 A605 A505 A405 AB05 AA05 |
| Expert | A905 A805 AF05 AE05 AD05 AC05 B305 B205 B105 B005 |

The game rejects expert stage 9 (B005), so that case has to use `start poke 9 expert`.

## Reference configuration (exact)

| Item | Value |
|---|---|
| Code | `pre2_recon` `c/*.c` and `native/*.c`, compiled in place (`-std=c11 -fwrapv`, recon warnings off); `build/host/image_data.c` is the memory image |
| Machine | the recon logical machine: CPU class 3 (386), BIOS fold 0 (code seed 0020h), Sound Blaster at 220h IRQ 7 |
| Date | 1995-06-01 unless the scenario says otherwise |
| Audio | SB reference device path (`audio=sb`). `--audio native` produces the same trace (verified) |
| Video | `vga_memory_off = 1`: video memory not modelled, which is the recon's production setting and gives the same game. The compositor runs only with `--frames`, and it is pure presentation: brief and full+frames traces compare equal |
| Load model | period: 30 ms per file open plus 10 µs per byte |
| VGA bus model | period: 0.5 µs per video-memory access, 1 µs per port access |
| Front end | driven by timed scan codes (see "Front-end driver") |

These values are recorded in the `# reference` header line.

## The recon is not modified

The recon checkout is only read. The tracer observes the game through two mechanisms:
- The machine's own hooks: `rt_on_service`, `rt_on_audio_command`, `rt_on_pcm`, `rt_key_at`
  and `rt_request_quit`.
- GNU ld `--wrap` of fourteen cross-TU functions (four of them only for `--empty-above-map`). They are listed in `CMakeLists.txt` and described
  in [TRACE.md](TRACE.md), "Hook points".

`--wrap` only redirects calls from another translation unit. Every wrapped call site used here
is a cross-unit call: MainFrameStep in `c/game.c` calls functions defined in other units. No
patch and no copied source was needed.

## Hook points

The hook points are described in [TRACE.md](TRACE.md), "Hook points: when each record is
taken". In short:
- Tick begin is at the head of MainFrameStep, where pokes and keys are applied.
- Tick end is after UpdateCameraShake, where the T record is written. On a CF=1 return of
  UpdateLevelState, the T record is written there instead.
- P records are written before a sequence runs.
- N records are written after each DrawSpriteObjects pass inside a sequence or the cave
  mini-tick.

## Front-end driver

Scan codes are injected with `rt_key_at` at service points, timed by logical time. A tap is a
make code followed by a break code 100 ms later.

The driver steps are:
1. Boot: a RETURN tap every 1.2 s until the phase is `RunFrontEnd()`. This skips the Titus,
   present and title screens.
2. Menu: wait 1 s. Then tap `1` (mode select) or `2` (ENTER CODE). For `start demo`, do
   nothing, so the demo starts by itself.
3. Wait until FrameCallback is the screen's frame handler and WavePhase has advanced.
4. Mode select: tap Right until ExpertFlag matches, then RETURN.
5. ENTER CODE: type the four characters.
   - The driver waits after each character until CodeInputCount has advanced.
   - The `2` that opened the screen can arrive as a stray first digit. If CodeInputCount runs
     ahead, the driver fills the entry with `0`.
   - When the game rejects the code (CodeEntryState = 1), the driver waits for the error
     display to end and types the code again, up to 3 times. After that the trace ends with
     `end reason=code-rejected`.
6. After the front end, assist taps send a RETURN every 1.2 s when no gameplay tick has
   started for 3 s. This continues through the castle picture, the tally and the game-over
   screen.
   - It never runs during the world-map scroll-in.
   - It never runs in a demo.

## Load-time model and timing-dependent fields

Loads and VGA bus time advance logical time, and so does the front end, whose screens are
paced by timers. The timer ISR advances `SlowTickCount` (the BIOS slow tick, `loc_17C0`),
`TimerTickCount` and the audio stream. Gameplay itself is paced by WaitSoundTicks inside
PresentFrame (3 timer ticks per frame).

So the gameplay state does not depend on wall time: inputs are applied per tick, not per
millisecond. The exceptions are these fields:

| Field | Depends on | Gameplay effect |
|---|---|---|
| `core.SlowTickCount`, `core.SlowTickCount@begin` | the logical time before the level: front-end screens reset it to 0 and test it (`c/screens.c`, `c/credits.c`), and then the map scroll-in and LoadLevel add the load time | **Yes**: UpdatePlayer's idle-animation table search uses `SlowTickCount & 1FFh`. Otherwise it only advances. Observed per-tick deltas are 0 or 1, larger across sequences and pause |
| `input.InputLogCursor` | front-end input history | none in gameplay |
| `life.FrameKeptPace` (in the `life` range) | timer phase against the frame pace | none: PresentFrame's test has identical branches |
| `audio` of tick 0 of a segment | which audio commands the front end, map and load issued | none |
| `RandomSeed`, WindRand* | not timing-dependent: RandomSeed is 1234 at every level start in all 23 traces and then advances only from gameplay | n/a |

Measured: with `--fast-load --fast-vga` against the period model, the strict comparison
diverges only in SlowTickCount at T 0:0 (0121 against 0129, a constant offset over the
segment). `--frontend-tolerant` compares equal (respawn scenario, 464 records).

Within a segment, `SlowTickCount@begin` of tick k always equals `SlowTickCount` at the end of
tick k-1. This was checked on all 23 reference traces. The timer increments therefore land
inside the tick, essentially in PresentFrame's WaitSoundTicks. The value UpdatePlayer reads is
the tick-begin value, except in a tick that pauses: WaitWhilePaused runs inside UpdatePlayer
and lets the timer advance first.

### Pinning SlowTickCount on the native side

The native engine does not model load time. It should still keep a SlowTickCount counter with
the game's semantics: +1 per BIOS slow tick, and the front-end resets. In a lockstep or
verification run it should pin that counter from the reference trace:

1. Per tick (recommended, exact):
   1. The runner reads `core.SlowTickCount@begin` of each `T <seg:tick>` record from the
      reference trace.
   2. At tick begin, right after applying pokes and before any game logic, it writes that
      value into the native SlowTickCount.
   3. The native dumper writes `SlowTickCount@begin` as the pinned value and `SlowTickCount`
      as the counter at tick end.

   The native timing model then decides only the in-tick advance. That advance is checked by
   `core.SlowTickCount`. To ignore that check too, use `--ignore core.SlowTickCount`.
2. Per segment (cheaper): pin once at tick 0 of each segment from that segment's
   `SlowTickCount@begin`, and let the native model advance it. Any drift then shows up as a
   SlowTickCount divergence. It changes gameplay only when the player idles long enough for
   the idle-animation lookup to pick a different entry.

In both cases, do not use `--frontend-tolerant` once pinning is in place: it hides the field.
Use `--frontend-tolerant` only for runs that are not pinned.

## Scenarios (starter set) and reference results

Every starter scenario holds the same input pattern:
- `right` held throughout.
- `up` (jump) for 4 of every 24 ticks.
- `fire` for 2 of every 16 ticks.

Level scenarios also poke `Lives=09` so that a level is not cut short by a game over.

| Scenario | Start | What it covers | Ticks | Result |
|---|---|---|---|---|
| level00..level07 | ENTER CODE 0..7 beginner | stages 1-8 | 600 | ran to max-ticks; respawns in 01, 03, 04, 05, 07 |
| level08 | ENTER CODE 8 expert | id 8 | 600 | ok |
| level09 | poke 9 expert | id 9 (B005 is rejected) | 600 | ok |
| level0A, level0B, level0C, level0E | code 3/2/1, poke 9 expert; `LevelEndMode=FF` at 0:0 | warp rooms through the original warp transition | 1+600 | ok; 2 segments |
| level0D, level0F | code 2/6; `CurrentLevel=0C/0E LevelEndMode=01` at 0:0 | the exit remaps 2→0C(→0D) and 6→0E(→0F) | 1+600 | ok |
| attract | demo | attract demo playback | 2842 | the demo exits the level → front end; one cave mini-tick |
| respawn | new beginner, F1 at 120 | death bounce (60 nested frames) and checkpoint respawn | 400 | ok |
| exit_tally | new beginner, `LevelEndMode=01` at 0:300 | exit sequence (iris, walk, pot, tally, about 280 nested frames) into level 1 | 500 | ok; 2 segments |
| warp_bonus | code 3, `LevelEndMode=FF` at 0:100 and 1:150 | warp into room 0A and back (warpreturn tally) into id 4 | 450 | ok; 3 segments |
| gameover | new beginner, F1 at 60, 160 and 260 | two respawns, then lifelost → game-over screen → front end | 261 | ok |
| giveup | new beginner, F2 at 80 | F2 ends the game | 81 | ok |
| expert_new | new expert (mode select), `p` at tick 50 | expert stage 1 and pause | 600 | ok; SlowTickCount advances 11 over the pause |

Every run is deterministic: two runs are byte-identical. No reference crash and no
unsupported path was hit.

Further scenarios (docs/VERIFICATION.md lists what each covers): `fe_beginner`, `fe_expert`,
`fe_code`, `fe_castle`, `fe_attract` (front end by timed keys, `start keys`, `timing fast`),
`ending`, `ending_1993` (EndSignal FFh on level 0Eh), `boss02`, `boss02_defeat`, `boss08`
(the sprite boss), `checkpoint` (respawn at a touched checkpoint), `opening`, `ropes` and
`killed_twice`.

The pokes stand in for things that are slow to reach by play, such as touching an exit or a
warp object (LevelEndMode) or a level the front end cannot select (`start poke`). A poke writes
exactly what the original code writes at that point. It happens at tick begin, so the native
runner must apply the same poke at the same point.

## What the oracle proves and what it does not

**It proves:**

If compare.py reports equal, then for that scenario and input schedule the native engine
matches the verified reconstruction tick by tick in all of the following:
- the player, camera, input, progress, life, misc and core state;
- every active object record, through the group hashes, which cover render slots, effects,
  entities, terrain, triggers, secret cells, bosses, level-5 and level-9 state, the flake
  table and the whole level map;
- the audio commands of each tick;
- the sequence of lifecycle events: level starts, sequences, level ends and respawns;
- the nested frames of the death bounce, the exit/tally sequence, the game-over screen and
  the cave trigger;
- with `--frames`, the presented frame and palette;
- with `--pcm`, the mixed audio.

The reconstruction itself is verified against the original executable (pre2_recon's
equivalence work). The oracle therefore carries that equivalence over to the native engine for
the paths a scenario exercises.

**It does not prove:**
- Anything about paths that no scenario runs.
- Behaviour that depends on timing different from the reference profile: CPU class, BIOS
  fold, real load times, or other SB settings.
- State that is not traced:
  - Non-labelled scratch outside the listed ranges.
  - Video memory: `vga_memory_off`. `--frames` checks the presented result instead.
  - The front-end screens' internals: they are only driven, and their markers are compared
    only with `--strict`.
- Frame timing and the audio stream's alignment to frames.
- Input that arrives in the middle of a tick: all input is applied at tick begin.
- Within-tick ordering, beyond what the end-of-tick state, the P/N records and the audio
  command order reveal.

## Guidance for the native-side dumper and runner

1. **Runner.**
   - Parse the same `.scn` file. The grammar is above, and `ref_scenario.c` is about 150 lines.
   - Start the game with the scenario's `start` directive without going through the front end:
     - `new` and `code N` mean CurrentLevel N (0 for `new`) and the ExpertMode of the mode.
     - `poke N` means level N.
     - `demo` means attract playback.
   - Keep the front end out of the comparison. Only gameplay records are compared by default.
2. **Tick begin**, at the head of the native MainFrameStep equivalent. Do these in order:
   1. Apply the pokes for `seg:tick`, by label name.
   2. Pin SlowTickCount (see above).
   3. Apply the key set: releases, then presses, in scan-code order, with the KeyboardIsr
      effects. Those effects are LastScanCode, KeyDownTable, and the F3 toggle on a make.
   4. For a tick that holds `p`, the native pause must resume within the same tick.
3. **Tick end**, after the camera-shake step:
   - Write the T record: sections in order, names and widths as in TRACE.md.
   - Write the hash line over the same text the reference would print. The simplest way is to
     build every group line and hash it, printing the lines only at full level.
4. **Sequences.**
   - Before running a sequence, write `L sequence kind=` and a P record.
   - Write an N record after each sprite pass inside it.
   - At the end:
     - If it is a level end, write `L levelend ax=...` followed by the T record, which takes
       the place of the tick-end record.
     - Otherwise write `L respawn`.
   - Number the nested frames per kind from 0. The game-over frames are numbered separately
     from the bounce frames.
5. **Pointers.**
   - Keep a reverse map from native object handles to the reference's symbolic names: `S<i>`
     for render-slot index i, `E<i>` for entity-arena record i (stride walk), and
     `Label[+off]` for tables.
   - Wherever the native engine stores an index instead of a pointer, convert it when
     dumping.
6. **Audio.**
   - Record each audio command (kind, id and source) when it is issued, in order.
   - Flush the list into the next record.
7. **Start of a comparison.**
   - Begin with brief traces and `--frontend-tolerant` until load-time pinning exists. Then
     drop that flag.
   - Use `--ignore` and `--ignore-section` only for fields whose native counterpart does not
     exist yet. Keep a written list of those fields.
