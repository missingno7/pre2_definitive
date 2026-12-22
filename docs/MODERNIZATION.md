# Modernization

The engine started as a faithful translation of the reconstructed original program. Its behaviour
is the game's; its form still carries the original's machine: register-named variables, 8- and
16-bit wrap-around helpers, data-segment offsets in comments, sentinel values, scratch fields.
This phase removes that form while the behaviour stays exactly the same. It is the working record
of that phase: read it before continuing the work, and update it with every batch.

## Outcome (after batch 8)

The phase is finished. An independent review after batch 7 found one bounded pass of moving and
naming left, and batch 8 did it; what that review called cosmetic remains (comment density,
provenance notes on most comments), and some state waits on the trace format (below). Gameplay is unchanged:
every comparison with the reconstruction and with v0.1.1 is equal, as it was before the phase.

**Architecture.**

- One authoritative simulation: every routine is a free function on `Sim` (the game state, the
  immutable assets, the configuration, the step's outputs). The state is grouped by subsystem and
  owner (the player, the follow camera, the shake, the lights, the bonus, the life's outcome, the
  clock, the world; health, wind, the tree fight), not by the original's memory blocks; when a
  group is reset is said by the reset functions.
- Typed state: signed positions and speeds; enums for the player's states and animation keys,
  the front-end phases, the sequences, the level flags, the ends of a game and a level, the slot
  roles; bools for flags; one `u32` score; the sprite frame word's bits by name.
- One allocation convention for the pools; "nothing here" sentinels gone where only code read
  them.
- The original machine in named places only: reads past tables in `game/original_layout.hpp`,
  the sound core's layout quirks in `audio/core/quirks.hpp`, the display hardware in
  `VideoState`, keys as scan-code identities (the joystick code is gone).
- The modern modes (widescreen simulation, modern camera) behind one policy, `ViewState`, instead
  of branches in gameplay routines.
- Rules with one home each: level progression (`game/levels.hpp`), the random generators
  (`game/random.hpp`), the wind, the tree fight, the hero's health, the camera's position, the
  spawners' activity, the render-slot identity (four writers, checked by the tests in every
  build).
- Names from the game, not the executable: settled from the sprites, the code's use, blues (p2)
  and the owner (docs/GLOSSARY.md); docs/ARCHITECTURE.md describes the engine as it is.

**Debt** (`tools/modernize/debt_metrics.sh`, src):

| | lines | regs | helpers | narrow | hex | addrs | asmcmt | quirks |
|---|---|---|---|---|---|---|---|---|
| v0.1.1 | 32,959 | 2,253 | 1,171 | 925 | 3,336 | 976 | 36 | 91 |
| after batch 8 | 34,973 | 16 | 54 | 723 | 2,614 | 5 | 2 | 85 |

What is left is meant: the 16 "registers" are `dx` for a horizontal distance, `ch` for a channel
and a character, and `cl` in a scene comment; the 54 helpers are byte halves where a quirk works
on one byte; most hex literals are bit masks, tile and frame ids and table data; the 5 addresses
are provenance notes of extracted tables (and one false match); the 85 traps mark original paths
the shipped game cannot reach. Lines grew by 6%: comments that explain rules, named constants,
the identity check and its tests.

**Verification of the final tree** (main after batch 8): the gate (build with warnings as errors,
ctest 58 of 58, the corpus, run_all 34 of 34, 564 sampled scenarios equal); every generated
scenario (11,279, 0 not equal, 3 known: the documented null-animation walk); run_all
`--pictures` and `--frames` 34 of 34 each; `--soak 3000` 16 of 16; the fade test; MSVC /W4 /WX; a
build without NDEBUG (ctest 59 of 59); the state map 0 problems. Mutation (300 faults, seed 23):
195 of the 297 that build noticed, against 214 of 300 at v0.1.1. The sample is drawn from the
lines as they are now, so it is not the same faults: the wind moved out of a presentation file the
tool skips and four of its faults survive (the corpus does not hold the wind's timing), and others
are writes that only the trace reads, drawing in the runtime and boundary flips no case reaches.
The sweep, not the mutation sample, shows that behaviour is unchanged; the sample shows where the
corpus is thin. The state probes (simulation hash of every tick in all modes, widescreen, cave
edge, modern camera, scene coverage) were equal to their baseline after every commit of batches
6b to 8.

**Performance and memory:** about 4% slower than v0.1.1 in the classic mode (3% at 640 pixels,
4.5% with the modern camera), spread over the typed accessors, with no hotspot; 8,000 times
faster than real time either way. Memory the same (state 283,768 bytes against 283,864; peak
working set unchanged). Details: "Performance and memory".

**Kept from the original machine, and why:** "Historical dependencies kept" below.

**Uncertain, and future work:**

- Names chosen from the code's use without a picture: `boss_anim_request`, `tile_anim_phase`,
  `vscroll_step_table`, `TreeLeaf`. Two small hoppers (155h, 156h) have no known species.
- `tree_phase`'s high byte is never set: from reading every writer, not a proof.
- Six latent edges (the review after batch 5, items 2 to 7) are equal for every value the shipped
  game produces and rest on a stated invariant.
- State kept only because the reference trace prints it (`TraceOnlyLife`, `Scratch`,
  `FollowerOverlapMode`): it goes when the trace format stops printing it, which means changing
  the reference tracer's output too.
- The modern modes have no reference program: they are held by the comparison with v0.1.1, the
  probes and their tests. A few faults in their branches get past those (the pan into a cave and
  the pickups in the top row, in the widescreen simulation).
- ~~The corpus is thin on the wind and on the camera's fine scroll~~: the wind has its cases now, and
  the fine scroll's survivors were all in the modern camera ("After the phase" below).
- The PNG writer and crc32 are copied in the shell, the headless tool, three probes and a test.
- A worktree skips `audio_parity` unless `PRE2_RECON_DIR` is given.

## The rule

Behaviour is kept; implementation is free.

- **Kept, because it is observable:** update order, timing, collision, movement and physics,
  animation timing, creature decisions, random numbers and the order they are drawn in, integer
  rounding and overflow where a result depends on it, the camera, transitions, input timing, sound
  commands and their order, the picture, and every quirk of the original that a player can meet.
- **Free to change:** names, types, the layout of state, the split of routines into functions,
  control flow, how an intermediate value is computed when the result is the same, scratch
  storage, sentinels that only mark "nothing here", and every comment.
- **Needs evidence before it is dropped:** state that looks unobservable may still steer a later
  tick. A field or quirk is removed only when the gate below stays equal and its readers are
  known (dependency, continuation run, or a scenario that reaches it).

Where an exact historical computation matters (an arithmetic shift of a negative speed, a 16-bit
wrap of a position, a table read past its end), it lives in one small named function with a test,
not spread through the gameplay code as casts.

## Two references

| Reference | For | Where |
|---|---|---|
| The reconstruction (`pre2_recon`), through `pre2-ref-trace` | everything the original does | `build/verification` |
| The engine as released in 0.1.1 (`v0.1.1`, commit `637be98`) | the modern features the original lacks: widescreen, the modern camera, smooth presentation, enhanced audio, settings | `build/wt-baseline` (a worktree at the tag, built with `-DPRE2_WERROR=ON`) |

## Gate

Every batch passes `tools/modernize/gate.sh BUILD [SAMPLE] [FAMILIES]` before it is committed:

1. the build, warnings as errors;
2. ctest, all of it except the four-minute fade test (it runs at milestones);
3. the corpus (`ctest -L behaviour`, 528 recorded cases, no reference needed);
4. the 35 reference scenarios (`tools/headless/run_all.py`: whole state, tick by tick);
5. a sample of the 11,622 generated scenarios, or every scenario of the families the batch
   touches (`verification/behaviour/discover.py`).

At milestones also: the full generated sweep, `run_all.py --pictures`, `--frames` and
`--soak 3000`, the fade test, the MSVC build, and the mutation sample (`mutate.py`), which shows
that the corpus still notices faults after a batch.

Expected results are never regenerated from the engine under test. A comparison that fails is a
finding: it is explained and fixed, never masked. The trace writer (`tools/headless/trace.hpp`,
`trace_*.cpp`) is the observation layer: it prints native state under the reference's names, so
when a batch changes how state is stored, the writer changes with it and the comparison stays the
same. The corpus compares gameplay facts (`tests/behaviour/replay_test.cpp`), not fields.

## Measurements

`tools/modernize/debt_metrics.sh` counts, per directory, in code (comments excluded unless named):

| Column | Counts |
|---|---|
| regs | identifiers named after x86 registers (`ax`, `bx`, `dl`, `si`, ... and `ch`) |
| helpers | calls of the bit-width helpers of `core/int.hpp` (`w16`, `s16`, `sar16`, `lo8`, ...) |
| narrow | `static_cast` to an 8- or 16-bit type |
| hex | hexadecimal literals of two digits or more |
| addrs | original addresses anywhere, comments included (`cs:698C`, `loc_5D83`, `78C6h`) |
| asmcmt | comments that narrate instructions (`xchg dl, dh`, `sar ax`). Recounted after batch 5: the first pattern took English ("the edge test c…", "a push of") for a mnemonic. With a register or memory operand required, the baseline has 36 and the code after batch 5 has 2 (both `cbw`, describing a sign extension, not narrating). The tables keep the first pattern's figures. |
| quirks | `unreachable_quirk` traps |

Some counts are not all debt: a hex literal is right for a bit mask or a tile id, `ch` can be a
channel, and a trap for an unreachable original path may be the honest answer. The counts show
where to look and how far a batch went; the review decides what is left on purpose.

### Baseline (v0.1.1)

| dir | lines | regs | helpers | narrow | hex | addrs | asmcmt | quirks |
|---|---|---|---|---|---|---|---|---|
| core | 259 | 0 | 18 | 24 | 106 | 1 | 0 | 1 |
| assets | 2596 | 51 | 6 | 30 | 166 | 72 | 3 | 0 |
| game | 12336 | 1506 | 1094 | 496 | 833 | 754 | 29 | 81 |
| audio | 2392 | 212 | 3 | 40 | 552 | 16 | 1 | 0 |
| runtime | 4356 | 301 | 48 | 240 | 237 | 123 | 8 | 9 |
| render | 2674 | 123 | 2 | 77 | 339 | 9 | 5 | 0 |
| app | 4302 | 51 | 0 | 7 | 1094 | 1 | 0 | 0 |
| platform | 2805 | 2 | 0 | 1 | 0 | 0 | 0 | 0 |
| shell | 1239 | 7 | 0 | 10 | 9 | 0 | 2 | 0 |
| **src** | 32959 | 2253 | 1171 | 925 | 3336 | 976 | 48 | 91 |

Baseline verification (build/mod at 637be98, MinGW GCC, Release): ctest 57 of 57; corpus 459
cases, 0 differ; `run_all.py` 34 of 34; generated sweep 11,279, 0 not equal, 3 known (the null
animation walk); 1/20 sample 564, 0 not equal; mutation 214 of 300 noticed (seed 23).

### After batch 1 (a81a345)

| dir | lines | regs | helpers | narrow | hex | addrs | asmcmt | quirks |
|---|---|---|---|---|---|---|---|---|
| core | 259 | 0 | 18 | 24 | 106 | 1 | 0 | 1 |
| assets | 2596 | 51 | 6 | 30 | 166 | 72 | 3 | 0 |
| game | 13162 | 24 | 25 | 595 | 406 | 183 | 11 | 78 |
| audio | 2650 | 32 | 3 | 121 | 567 | 6 | 2 | 0 |
| runtime | 4579 | 35 | 1 | 167 | 80 | 0 | 3 | 9 |
| render | 2674 | 123 | 2 | 77 | 339 | 9 | 5 | 0 |
| app | 4302 | 51 | 0 | 7 | 1094 | 1 | 0 | 0 |
| platform | 2805 | 2 | 0 | 1 | 0 | 0 | 0 | 0 |
| shell | 1239 | 7 | 0 | 10 | 9 | 0 | 2 | 0 |
| **src** | 34266 | 325 | 55 | 1032 | 2767 | 272 | 26 | 88 |

src/game: register names 1,506 -> 24, width helpers 1,094 -> 25, addresses 754 -> 183. The
narrowing casts rose (496 -> 595) because the helpers became casts into still-unsigned fields;
batch 2 retypes them. render, assets and app are untouched so far.

### After batch 2 (signed fields; measured on its merge with the render, assets and app cleanup)

| dir | lines | regs | helpers | narrow | hex | addrs | asmcmt | quirks |
|---|---|---|---|---|---|---|---|---|
| core | 269 | 0 | 18 | 27 | 106 | 1 | 0 | 1 |
| assets | 2615 | 0 | 6 | 28 | 139 | 37 | 2 | 0 |
| game | 13141 | 24 | 25 | 371 | 383 | 182 | 12 | 78 |
| audio | 2667 | 0 | 3 | 121 | 563 | 4 | 2 | 0 |
| runtime | 4579 | 35 | 1 | 130 | 79 | 0 | 3 | 9 |
| render | 2616 | 4 | 0 | 55 | 317 | 0 | 4 | 0 |
| app | 4305 | 0 | 0 | 7 | 1086 | 0 | 0 | 0 |
| platform | 2805 | 2 | 0 | 1 | 0 | 0 | 0 | 0 |
| shell | 1239 | 7 | 0 | 10 | 9 | 0 | 2 | 0 |
| **src** | 34236 | 72 | 53 | 750 | 2682 | 224 | 25 | 88 |

The signed fields took the narrowing casts of src/game from 595 to 371 and of src/runtime from
167 to 130 (before the merge: src 1,032 -> 776). tools/headless 213 -> 215, tests 157 -> 152.

### After batch 3 (pools, sentinels, frame word, duplicates; 01a9c76)

| dir | lines | regs | helpers | narrow | hex | addrs | asmcmt | quirks |
|---|---|---|---|---|---|---|---|---|
| core | 269 | 0 | 18 | 27 | 106 | 0 | 0 | 1 |
| assets | 2631 | 0 | 6 | 28 | 140 | 0 | 1 | 0 |
| game | 13247 | 7 | 21 | 367 | 363 | 1 | 12 | 78 |
| audio | 2667 | 0 | 3 | 121 | 563 | 2 | 2 | 0 |
| runtime | 4545 | 0 | 1 | 123 | 70 | 0 | 3 | 9 |
| render | 2616 | 0 | 0 | 55 | 317 | 0 | 4 | 0 |
| app | 4305 | 0 | 0 | 7 | 1086 | 0 | 0 | 0 |
| platform | 2805 | 2 | 0 | 1 | 0 | 0 | 0 | 0 |
| shell | 1239 | 7 | 0 | 10 | 9 | 0 | 2 | 0 |
| **src** | 34324 | 16 | 49 | 739 | 2654 | 3 | 24 | 88 |

Against the start of the batch (10e5995): src hex literals 2,687 -> 2,654 (game 388 -> 363, runtime
79 -> 70), narrowing casts 748 -> 739, width helpers 51 -> 49. The lines grew by 75: the named
accessors, predicates and comments outweigh the copies removed.

### After batches 4 and 5 (original layout, hardware state, simulation profile)

| dir | lines | regs | helpers | narrow | hex | addrs | asmcmt | quirks |
|---|---|---|---|---|---|---|---|---|
| core | 269 | 0 | 18 | 27 | 106 | 0 | 0 | 1 |
| assets | 2627 | 0 | 6 | 28 | 136 | 0 | 1 | 0 |
| game | 13267 | 7 | 20 | 361 | 346 | 2 | 9 | 77 |
| audio | 2667 | 0 | 3 | 121 | 563 | 2 | 2 | 0 |
| runtime | 4545 | 0 | 1 | 123 | 68 | 0 | 3 | 9 |
| render | 2616 | 0 | 0 | 55 | 317 | 0 | 4 | 0 |
| app | 4305 | 0 | 0 | 7 | 1086 | 0 | 0 | 0 |
| platform | 2805 | 2 | 0 | 1 | 0 | 0 | 0 | 0 |
| shell | 1239 | 7 | 0 | 10 | 9 | 0 | 2 | 0 |
| **src** | 34340 | 16 | 48 | 733 | 2631 | 4 | 21 | 87 |

Against the start (efd2321; src 34,326 lines, 739 narrowing casts, 2,654 hex literals, 88 traps):
narrowing casts 739 -> 733, hex 2,654 -> 2,631 (game 363 -> 346), traps 88 -> 87: the joystick's
went, the frame metrics' two copies became one, and the planar tile graphics have a new one
(original_layout.cpp holds 7 that were spread over five files). Instruction-like comments 24 ->
21: the counter's false matches ("hitbox test", "ceiling push") were reworded where the text
moved. These batches moved code more than they removed it: the reads past tables are in one
file, and the joystick (about 90 lines) went.

### After batch 6a (names, present.hpp, comments)

| dir | lines | regs | helpers | narrow | hex | addrs | asmcmt | quirks |
|---|---|---|---|---|---|---|---|---|
| core | 269 | 0 | 18 | 27 | 106 | 0 | 1 | 1 |
| assets | 2627 | 0 | 6 | 28 | 136 | 0 | 1 | 0 |
| game | 13249 | 7 | 20 | 361 | 342 | 2 | 0 | 76 |
| audio | 2667 | 0 | 3 | 121 | 563 | 2 | 0 | 0 |
| runtime | 4545 | 0 | 1 | 123 | 68 | 0 | 0 | 9 |
| render | 2616 | 0 | 0 | 55 | 317 | 0 | 0 | 0 |
| app | 4305 | 0 | 0 | 7 | 1086 | 0 | 0 | 0 |
| platform | 2805 | 2 | 0 | 1 | 0 | 0 | 0 | 0 |
| shell | 1239 | 7 | 0 | 10 | 9 | 0 | 0 | 0 |
| **src** | 34322 | 16 | 48 | 733 | 2627 | 4 | 2 | 86 |

Against batch 5's end measured with today's counter (9d7bc80: src 34,340 lines, hex 2,631, addrs
4, asmcmt 2, traps 87): the dead hit test's trap went with it (87 -> 86), hex 2,631 -> 2,627. The
counter does not see comments, where most of this batch's work is: register names in comments
went from 16 to 1 (the "DS image", the headless tool's dump of the original's data segment;
the generated palette table and the sound core not counted), `+0Ch`-style record offsets in
records.hpp from 58 to 0 (STATE_MAP carries them).

### After batch 6b (state types, signals, levels by name; merged with batch 6a)

| dir | lines | regs | helpers | narrow | hex | addrs | asmcmt | quirks |
|---|---|---|---|---|---|---|---|---|
| core | 269 | 0 | 18 | 27 | 106 | 0 | 1 | 1 |
| assets | 2655 | 0 | 6 | 28 | 140 | 0 | 1 | 0 |
| game | 13482 | 7 | 22 | 364 | 345 | 2 | 0 | 75 |
| audio | 2667 | 0 | 3 | 121 | 563 | 2 | 0 | 0 |
| runtime | 4603 | 0 | 1 | 114 | 67 | 0 | 0 | 9 |
| render | 2614 | 0 | 0 | 55 | 316 | 0 | 0 | 0 |
| app | 4305 | 0 | 0 | 7 | 1086 | 0 | 0 | 0 |
| platform | 2805 | 2 | 0 | 1 | 0 | 0 | 0 | 0 |
| shell | 1239 | 7 | 0 | 10 | 9 | 0 | 0 | 0 |
| **src** | 34639 | 16 | 50 | 727 | 2632 | 4 | 2 | 85 |

Against batch 6a's end: narrowing casts 733 -> 727 (runtime 123 -> 114: the iris centre and the
intro hop are signed), traps 86 -> 85 (the level segment's), helpers 48 -> 50 (the tile index's
lo8/hi8, written again). Hex 2,627 -> 2,632: the new enums give their original byte values
(`GameEnd::Ending = 0xFF`) on purpose. Lines +317: the state types and their comments, the
per-state and per-stage functions, the level names, role_of.

### After batch 7 (player state, slot identity, one rule each)

| dir | lines | regs | helpers | narrow | hex | addrs | asmcmt | quirks |
|---|---|---|---|---|---|---|---|---|
| core | 269 | 0 | 18 | 27 | 106 | 0 | 1 | 1 |
| assets | 2655 | 0 | 6 | 28 | 140 | 0 | 1 | 0 |
| game | 13661 | 7 | 22 | 362 | 338 | 2 | 0 | 75 |
| audio | 2667 | 0 | 3 | 121 | 563 | 2 | 0 | 0 |
| runtime | 4540 | 0 | 1 | 113 | 67 | 0 | 0 | 9 |
| render | 2614 | 0 | 0 | 55 | 316 | 0 | 0 | 0 |
| app | 4305 | 0 | 0 | 7 | 1086 | 0 | 0 | 0 |
| platform | 2805 | 2 | 0 | 1 | 0 | 0 | 0 | 0 |
| shell | 1239 | 7 | 0 | 10 | 10 | 0 | 0 | 0 |
| **src** | 34755 | 16 | 50 | 724 | 2626 | 4 | 2 | 85 |

Against batch 6b's end: hex 2,632 -> 2,626 (the frames and the platform bits by name), narrowing
casts 727 -> 724 (the landing bounce, the score's add, the restart value), lines +116 (the identity
writers and their check, the phase enums, the comments on the bosses' workspaces). Runtime -63: the
phases' constants moved to screen_state.hpp, sequence_of is gone. Shell hex 9 -> 10: the self-test's
score print splits the u32.

### After batch 8 (one home per rule)

| dir | lines | regs | helpers | narrow | hex | addrs | asmcmt | quirks |
|---|---|---|---|---|---|---|---|---|
| core | 269 | 0 | 18 | 27 | 106 | 0 | 1 | 1 |
| assets | 2655 | 0 | 6 | 28 | 140 | 0 | 1 | 0 |
| game | 13872 | 7 | 26 | 361 | 326 | 3 | 0 | 75 |
| audio | 2672 | 0 | 3 | 121 | 563 | 2 | 0 | 0 |
| runtime | 4542 | 0 | 1 | 113 | 67 | 0 | 0 | 9 |
| render | 2614 | 0 | 0 | 55 | 316 | 0 | 0 | 0 |
| app | 4305 | 0 | 0 | 7 | 1086 | 0 | 0 | 0 |
| platform | 2805 | 2 | 0 | 1 | 0 | 0 | 0 | 0 |
| shell | 1239 | 7 | 0 | 10 | 10 | 0 | 0 | 0 |
| **src** | 34973 | 16 | 54 | 723 | 2614 | 5 | 2 | 85 |

Against batch 7's end (2201b89, measured again: src 34,760 lines, audio 2,672): hex 2,626 -> 2,614
(the tile flag, the level boundaries, the warp sentinel, the camera's low bytes), narrowing casts
724 -> 723. Helpers 50 -> 54: `lo8` now names the low byte where code took it with `& 0xFF`
(`Camera::col_byte` / `row_byte`, the two low-byte frame compares). Addrs 4 -> 5 is a false match:
the head bump's comment names the null walk's frame 1651h. Lines +213 in game: the new types
(PlayerHealth, WindEntry, TreePhase, AnimKey, TraceOnlyLife), the level rules and their comments,
the quirk notes.

## Performance and memory

**Method.** An in-process benchmark built against a tree's libraries (the same source for v0.1.1
and main, since the `Game` API did not change): each of the 16 levels is started directly and run
for 300 s of logical time in 10 ms steps, with the faithful sound mixed and taken every step and a
fixed pseudo-random input (walk, jump, fire, crouch, changed every 7 steps). Three modes: classic,
widescreen simulation at 640 pixels, modern camera. Each figure is the best of 5 runs, and the
trees run alternately so a busy machine shows in both. A digest of every level's last player
position and level number must be equal between the trees: it was, in every mode and at every
merge (classic f940b41d3a4536fb, wide640 4bf3ebcc74d38523, modern 65765e7710edab1c). Hotspots were
found with a 1 kHz sampling profiler (suspend the thread, read its instruction pointer, symbolize
with nm). A process-level timing is no use: start-up dominates, and a level run ends at the level
clock's 900 s.

**The regression and its cause.** Before batch 7, main was about 11% slower than v0.1.1 (classic
584 -> 649 ms, wide640 1,141 -> 1,237, modern 595 -> 666). A bisect over the merges put about 6%
at the sound core on typed state (9018d01) and the rest at batches 4 and 5. The profile showed the
mixer 364 -> 574 samples, 309 of them in `scaled_sample`. The core's typed rewrite had moved the
volume-table lookup, done for every output byte of every channel, behind an out-of-line call that
also checked for the read past the table. e49fe62 puts the table read back inline; only a volume
past the table (a damaged module) takes the call. The PCM is unchanged (`audio_parity`,
`audio_faithful_quirks`).

**After batch 7** (00db0bd, quiet machine, three alternating rounds):

| mode | v0.1.1 | main | change |
|---|---|---|---|
| classic | 579-581 ms | 601-604 ms | +3.7% |
| wide640 | 1,128-1,131 ms | 1,147-1,161 ms | +2% |
| modern | 588-594 ms | 609-614 ms | +3.5% |

Rebuilt with fixed alignment (`-falign-functions=64 -falign-loops=32 -falign-jumps=32`, both
trees) the gap is 3.0%, 1.6% and 2.6%, so code placement is not the whole of it. The profile is
flat: no routine gained more than about 1% of the samples. The small gains are spread over the
typed accessors: `RenderSlots::header` decodes the slot's role where the original indexed one
table, the identity writers are calls, and so are the scheduler's peek and the spawner handlers'
dispatch. Inlining the four identity writers was tried and measured within noise (0.3%), so it
was not kept. Both trees run 16 levels of 300 s, 80 minutes of play, in about 0.6 s, roughly
8,000 times faster than real time, so the difference is not visible in play.

**After batch 8** (merge of batch 8, three alternating rounds): classic 606-609 ms (+4.2% on
v0.1.1, +0.8% on batch 7), wide640 1,166-1,173 ms (+3%), modern 616-619 ms (+4.5%); digests
equal. The profile is as flat as before; keeping the slot identity check out of line was tried
(`noinline`) and measured the same, so the extra 0.8% is the new named helpers spread thin like
the rest.

**Memory.** `sizeof(GameState)` 283,864 -> 283,776 bytes; the identity check's snapshot lives
outside the state, so its layout does not depend on NDEBUG. `Sim` is 32 bytes (four references). Peak working set, measured before batch 7: about 24 MiB for a
level run and 59 MiB from start-up, the same in both trees within 0.5 MiB. Headless executable
1,175,873 -> 1,171,361 bytes after batch 7, 1,190,355 after batch 8 (the slot identity check is
compiled into every build since then, switched on by the tests). `sizeof(GameState)` after batch
8: 283,768.

## Inventory

Ordered by what a reader gains, then by risk. Status is kept current.

| # | Finding | Where | Risk | Plan | Status |
|---|---|---|---|---|---|
| 1 | Register-named locals, instruction comments, original addresses in code | all of `game`, `runtime`; some `render`, `assets`, `app` | low (local; the gate covers it) | batch 1: six file groups in parallel (objects; player and input; presentation; effects and level; bosses, camera, sound, pools; runtime); render, assets, app after | done (batch 1, 2a, naming pass) |
| 2 | Positions and speeds stored as `u16`, so every use is cast back to signed (`s16`, `sar16`) | `records.hpp`, `state.hpp`, all users | medium: unsigned compares and logical shifts must stay where the original made them | batch 2: one record type at a time | done (19cc597) |
| 3 | Pool allocation answers in mixed conventions (bool inverted, sentinel index, output parameter) | `pools.cpp`, `effects_pools.cpp`, `objects_spawn.cpp` | medium: first-free order and exhaustion are behaviour | batch 3 | done (1175a6f) |
| 4 | Sentinels `0xFFFF`, `0x55AA`, `0xAA` as "nothing" | state defaults, pools | medium: some are read as data by quirks | batch 3, case by case | done (dcd7921) |
| 5 | Reads past the end of a table into the original's neighbouring data (vertical camera step table, `0x78C6`; the null record word `0x5651`) | `camera.cpp`, `state.hpp` `null_record_x` | high: reachable in play | batch 4: a bounded, named compatibility function each | done (8739420; `game/original_layout.hpp`) |
| 6 | Scan-code key identities, joystick calibration state, VGA-related fields | `core/keys.hpp`, `input.cpp`, `state.hpp` | low to medium | batch 4 | done (9937293; what stays: "Historical dependencies kept") |
| 7 | Modern-mode branches inside gameplay routines (widescreen simulation widths, modern camera) | `game/*` | medium | batch 5: one policy place | done (b986aa0; `ViewState`, game/view.hpp) |
| 8 | The architecture contract still says the algorithms are translated routine by routine | `docs/ARCHITECTURE.md` | none | rewrite with this phase | done (6bcd36e) |
| 9 | The faithful sound core keeps the original's data segment: a 64 KiB arena addressed by `DS_*` offsets, register-named locals | `src/audio/core` | medium: the PCM must stay bit-identical, aliasing may be relied on | batch 1, own agent; PCM compared with the reference and with 0.1.1 | done (9018d01) |
| 10 | The sprite frame word packs the frame number with drawn, flash and mirror bits; slot "free" is frame FFFFh | `records.hpp` `SlotHeader`, all users | medium | batch 3, with the sentinels (left by batch 2) | done (1e5092b) |

## Batches

Each entry: what changed, the gate result, what was learned. Newest last.

### Batch 0: baseline, tools, contract

`tools/modernize/gate.sh`, `tools/modernize/debt_metrics.sh`, this document (bda085f). The
released engine is built at `build/wt-baseline` as the second reference. `docs/GLOSSARY.md`
(78a331c): the names to use, from the reconstruction's glossary, the blues port and the player's
words. `docs/ARCHITECTURE.md` (6bcd36e): the contract now asks for the rule, not the machine.

### Batch 1: game terms, one agent per area

Each area was rewritten so its code says what happens in the game: register-named locals gone,
width helpers replaced by typed arithmetic, addresses moved out of comments, magic numbers named.
Every merge was followed by the gate on main (sample 20: 564 scenarios, 0 not equal) and the
picture and frame comparisons (34 of 34); each agent also swept its own families in full.

| Area | Merge | Families swept | regs | helpers | addrs |
|---|---|---|---|---|---|
| sound core | 9018d01 | PCM of all 34 scenarios, byte-identical | (arena) | | |
| hero, input | 85c8dab | 1,902 scenarios | 334 -> 2 | | 130 -> 0 |
| drawing (`present_*`) | 635b646 | 1,550 scenarios | 250 -> 0 | 234 -> 3 | 130 -> 36 |
| bosses, camera, sound, pools | 1e620be | 2,175 scenarios | 113 -> 2 | 176 -> 2 | 89 -> 1 |
| screens, play flow (`runtime/`) | 0f979cc | 1,055 scenarios | 301 -> 35 | 48 -> 1 | 123 -> 0 |
| effects, level | fdfc4d4 | 4,477 scenarios | 382 -> 0 | 252 -> 1 | 218 -> 27 |
| creatures, spawners (`objects*`) | 3ff9617 | 7,311 scenarios | 407 -> 0 | 197 -> 0 | 68 -> 0 |

Explicit 8/16-bit casts went up (65 -> 182 in the drawing files, 70 -> 157 in the bosses): the
width helpers became casts at the point of storage, because the state fields are still unsigned
and MSVC /W4 (C4244) warns on an implicit narrowing. Batch 2 retypes the fields and removes most.
The 35 register names left in `runtime/` are fields of `game/screen_state.hpp`, outside that
agent's files.

### Batch 2a: render, assets, app, audio front

One sprite blitter and HUD art lookup (`src/render/blit.hpp`) instead of copies in faithful.cpp
and screens.cpp; the animated tile tables built from their rule; one dialog colour set in the app;
named file-format fields in the module loader and the decoders; `gen_exe_tables.py` names tables
by label (the regenerated data bytes are unchanged). Register names: render 123 -> 4, assets
51 -> 0, app 51 -> 0, audio outside the core 32 -> 0. Gate on main after the merge: 57 of 57,
34 of 34, 564 scenarios 0 not equal; pictures 34 PASS, frames 34 PASS; render_fades passes;
MSVC 2022 /W4 /WX clean (43 targets). A scratch probe hashing every frame's picture, UI layer and
device audio across the modern settings (widescreen, interpolation, modern camera, wide
simulation, enhanced audio) stayed identical, and a deliberate one-constant change in the blitter
did change it.

### Batch 2b: signed positions and speeds and speeds

One agent (19cc597). The state's positions and speeds hold the types of their values: slot
X/Y and speeds, `facing` (+1 / -1 / 0), the particle life, the flies, rope dots, level-5 leaves,
the boss block and speeds, the platform deltas, shake rows, the scroll target, the checkpoint,
the last landing Y, the burst origin, the kind parameters, `score_class`, `sway`, the terrain's
displacement and speed, and the positions of entities, effect sources and platforms. Gone with
them: `x_of`/`vel_x_of`, `speed_word`, `wrapping_add` and most casts. `core/int.hpp` gained two
named views: `wrap16` (an int result as the original's 16-bit arithmetic leaves it) and
`as_unsigned` (the bit pattern, for the places the original compares, shifts or stores the value
unsigned; each use says why: the boss's energy thresholds and gauge, `BossMirrored`, the level-9
hit window, the jump body's `vel_x < 48` quirk, the particles' map edge, the rubble's life, the
falling platform's row, the camera band, a speed's sign as the mirror bit, the digit sort, the
widescreen view candidates). The trace writer and the DS image read the fields as their bit
patterns, so their text and bytes are unchanged.

Kept unsigned by the majority of their uses: `snow_wind` (flake count, `>> 3` logical; the clamp
reads it signed), `map_scroll_x/y` (ring offsets `/ 8`, `& 7`, the scroll end; the ring view and
the wave step read them signed), `energy`/`energy_pieces` (the two "below zero" tests read them
as signed bytes), `boss_dist_x` (0..32768).

Gate on the merge with main (3b0ce24): build and MSVC /W4 clean, ctest 57 of 57, 34 of 34
reference scenarios, sample 20: 564 scenarios, 0 not equal; every family in full: 11,195 scenarios,
0 not equal, 3 known (the null animation walk); pictures and frames 34 of 34. The 11,195 left out the
level9 family (84 scenarios; the brief listed 22 of the 23 families): swept on main after the
merge, 84 of 84 equal, so all 11,279 are equal.

### Naming pass (936ca51)

The glossary in code: glider (`has_glider`, `glider_lift`, `glider_run_up`, `glider_pitch`),
idle fidget, crouch walk, the lighter, the weapons club/hammer/axe/double axe, skull, grenade, bomb,
light switch, the pot on the stove, the gorilla's body/head/guard arm/strike arm, the tree's
branches and foliage, score popups, rope dots, the drifting rock and falling chandelier; the
popups by their sprites (heart, YUCK!!, SUPER!, YEAH!). Register-named fields named by what they
hold (`last_green`, `moved_in_pass`, `writes_since_retrace`, `restart_value`, `character`...);
the write-only `level_state_ax` removed. Original addresses left the src comments (224 -> 3: the
vertical scroll table offset its modelled quirk depends on, and the audio arena's layout file).
STATE_MAP and ROUTINE_MAP regenerated with the new types and names. Object code identical except
for the removed field. Gate after every step and on main after the merge; pictures and frames
34 of 34. Register names in src: 72 -> 16 (all `dx` as a delta field, `ch` as a character, or
shell text).

### Batch 3: pools, sentinels, the frame word, duplicates

One agent, four steps, the gate after each.

**The frame word** (1e5092b). `records.hpp` names its parts once: `frame_number()`, `drawn()`,
`flashing()`, `mirrored()`, `is_free()` (`kSlotFree`), `with_frame_number`, `with_pose` (number and
mirror, drawn and flash kept), `mirror_bit`, `flash_flipped`, `mirror_flipped`; `SlotHeader` has
`request_flash`, `clear_drawn`, `mark_drawn`. Storage is the same `u16`; a free slot still reads as
drawn, flashing and mirrored where the original relies on it (the level-5 mirror slot, the
0x1FFF frame of a flipped free word in the sprite pass).

**Pools** (1175a6f). Every allocator returns what it allocates: `alloc_child_record`,
`alloc_particle`, `find_free_projectile_slot`, the spawners (`Placed`) and `spawn_score_popup`
return `std::optional<unsigned>`; `spawn_effect_burst` returns how many particles it placed (the
original's DX was the Y speed of a one-particle burst, read only by the bomb's fan, which now
computes it). The original's parameter words became parameters: the burst origin and frame
(`Burst`), the overlap mode (`Reach::Body` / `Reach::Weapon`), the landing flag and depth
(`Overlap`, returned), the script's frame flags (`ScriptStep`), the pickup's taken frame, the
flood fill's marks (a local). The trace still prints `EffectOriginX/Y`, `EffectFrame`,
`LandingFlag`, `LandingDepth`, `ScriptFrameFlags` and `LastSpawnedChild`, so those writes stay,
each marked "observed by the trace"; `FollowerOverlapMode` is always 0 when the trace reads it and
is printed as 0. The stale popup slot is kept as a named quirk (`stale_popup`: the classic pool
keeps the previous slot, the widescreen simulation reports FFh). One fan of four
(`spawn_four_pickups`, `spawn_four_particles`) serves the bomb, the bosses' defeat and the
minotaur's sparkles; one bones frame `kBonesBurstFrame`.

**Sentinels** (dcd7921). One name each: `kRedrawRequest` / `kRedrawRequestAtLoad` with
`PresentState::request_full_redraw()` (55AAh, and AA55h from LoadLevel; the trace prints the word),
`kNoBridgeDip` beside `bridge_dip_cell` (renamed: it holds the dipped cell), `kUnusedTileIndex`,
`kNoSpriteBank`, `kWindScriptEnd`, `TerrainRef::kNone`. The records answer for their own:
`Entity::is_retired`, `EffectSource::is_unused`, `CellChange::is_consumed`,
`TerrainEntity::is_free`, `RopeDot::is_free`, `Fly::is_free`, `L5Projectile::is_free`.

**Duplicates** (6927fde). Merged only where the copies compute the same thing:
one `Sfx` enum in sound.hpp; `knock_back_player` for a creature's touch and the bosses (the bosses'
extra traction stays a separate `knock_back_sliding`; the hazard's and the skull's hurt pose is
one helper, without the throw); `tile_of`, `cell_at`, `cell_above/below`, `pixel_step`, `kMapRow`
and the slope rule `surface_depth` once in state.hpp (the property is widened by the caller,
signed for the creatures and the player's signed reads); `GameProgress::score()/add_score`;
`set_slot_frame` once in present.hpp (bosses, play flow, screens, projectiles,
`free_render_slot`); `spawner_of`, `child_slot_number` once in pools.hpp; the script step
`read_script_step` in script.hpp with `FollowJumps::One` (player, projectiles, intro scene) or
`All` (creatures, game-over orbits) as the visible difference; `set_dac_block_0_15` (the unused
`set_dac_block_0_to_15_if_flag`, the screens' copy and SetLevelPalette's loop); `camera_px_x/y`
for the modern camera and the margin capture; the pickup types in `pickups.hpp` with `weapon_of`
for the contact pass and `returns_after_death`.

Learned: the player's own `cell_at(int row, int column)` became an overload of the shared
`cell_at(i16 x, i16 y)` once `tile_of` returned `i16` everywhere, and its one call would have
silently resolved to the other (it compiled and was wrong). It is gone; its caller passes the
pixel position. A shared helper must not share its name with a different local one.

Gate after every step (build, ctest 57 of 57, 34 of 34 reference scenarios, sample 20: 564
scenarios, 0 not equal, anywhere 33 equal and 1 known). At the end (01a9c76): every
family in full, 11,279 scenarios, 0 not equal, 3 known (the null animation walk: anywhere 2,
cave 1); pictures 34 PASS, frames 34 PASS; MSVC 2022 /W4 /WX
clean (every target but the SDL app).

### Batch 4: the original's layout and its hardware

One agent, two steps, the gate after each.

**Reads into the original's neighbouring data** (8739420). One file,
`game/original_layout.hpp/.cpp`, has each read past a table as a bounded, named function whose
comment says what the original reads there, when it is reachable and why the value is what it is:
`vertical_scroll_step_as_read` (the 132-byte step table at 78C6h read on into the coarse table, the
jump arc and the weapon records, and back into its own pointer and the frame hot spots),
`null_record_x` / `kNullRecordImageX` / `kNullRecordY` (the two code-segment words at the start of
the data segment), `frame_metrics_as_read` (the frame numbers past the 460-frame tables: 1651h,
0D2Dh, 1938h, 1FFFh; the draw pass and the hit test share it now, they had two copies),
`frame_height_as_read` (the cell-change records behind the height table),
`player_anim_cursor_low_byte`, `attack_tail_y_offset` and `throw_tail_y_offset` (the weapon tails'
leftover Y), `tile_flags_wide`. Its header comment indexes the dependencies that stay with their
subsystem (the stray tile graphic, the level segment, the trap-block residue, the screens' font
and ring reads, the blitter's sprite source, the audio core). The constant blobs stay named tables
in `game/tables/` with their provenance (`kVScrollStepReadWindow`, `kFramePoseRowFESlot107`).

**Hardware-shaped state** (9937293). Removed where nothing observable depends on it:
- the joystick: on the reference machine CalibrateJoystick selects none and ReadJoystickTimes
  returns at once on every poll whatever the calibration state, so `Joystick`,
  `calibrate_joystick` and `read_joystick_axes` went (the trace never printed them; STATE_MAP and
  ROUTINE_MAP say why);
- the planar tile graphics LoadLevel wrote into the level segment: the backdrop overwrites them
  and the tile index in every shipped level (checked per level: level 7 comes closest, its
  graphics end 256 bytes before the backdrop does), so nothing reads them; a level that would
  outlast the backdrop stops the program (`unreachable_quirk`).
Renamed to what they model: `video_disabled` -> `display_blanked`, `pel_pan` -> `ring_pixel_pan`.
The rest is kept, each for a reason ("Historical dependencies kept").

Gate after each step: build, ctest 57 of 57, 34 of 34, sample 20: 564 scenarios, 0 not equal,
anywhere 33 equal and 1 known. The two probes (below) equal.

Learned: a commit split by hunks needs its own build. `git apply --cached` of the hunks without
a pattern staged the removal of `map_at` without its replacement; the build of the intermediate
commit caught it.

### Batch 5: one profile for the simulation's modes

ViewState (game/view.hpp) is the one place where the classic simulation, the widescreen
simulation and the modern camera differ (b986aa0). Gameplay reads the active window `geo` (which
is the original 320 x 176 window whenever the variant is off: `begin_level_view` and `view_stage`
set it, only the variant applies a region's geometry) or asks: `pools_grow()`, `has_region()`,
`summaries_from_map()`, `modern_camera()`, `extra_width_px()`. Outside view.cpp and pools.cpp
nothing reads `variant` or `modern.active`.

- Width rules read `geo`: `is_in_camera_window` (and `view_candidate`, true in the classic
  simulation), `cull_far_creature`, the patroller's reach, `spawn_dropper`, `spawn_roller`.
- Pools: `pool_note_use` marks nothing unless the pools grow; `alloc_rope_dot` is one search with
  one growth step; `spawn_rope_dots` ends the line at a full pool in both simulations (a full pool
  stays full through the line, so the original's loop finds nothing either); the pickup contact
  walk is one loop over both pools (classic: slots 23..74, as before); the stale popup slot and the
  effect draw list ask `pools_grow()`.
- The region rules ask `has_region()`: the camera limits, the cave trigger, the player's right
  edge. The summaries' rules ask `summaries_from_map()`; their four "each view cell" loops are one
  helper, `for_each_view_cell` (present_tiles.cpp).
- The idle look-around asks the camera (`look_with_modern_camera`, camera.cpp).
- Not changed: the margin capture is presentation and switches on `GameConfig::margin_sources`
  alone.

Leftovers (9ac1720): `map_at` (twice) is `LevelState::tile_at`; the tile-flag constants are one
set (assets/level_records.hpp); `shake_offset_bytes` (written, never read) is gone and
`hud_dirty_count` is a local of `update_hud`, neither printed by the trace; the intro creature's
`facing` (0 or FFFFh into a u16) is `bool faces_left`.

Every restructured modern-mode rule already had a direct test: `wide_pools` drives the point pool
to exhaustion and runs SpawnDebrisLine on it, `modern_camera` runs the look-around, `wide_sim_*`
and `wide_progression_*` play every level in the variant. Their output (not only their exit code)
was compared before and after, with two probes: `mod_probe` (presenter and modes) and a
simulation probe (16 levels x Beginner and Expert x two input patterns x classic, modern camera,
352, 480 with the modern camera and 640, plus attract: per-tick hashes of the player, camera, RNG,
score, view, every render slot in render order and the map, every published Scene and the audio
commands; 8,000 ticks each). All equal.

Gate after each step (sample 20: 564 scenarios, 0 not equal, anywhere 33 equal and 1 known;
probes and test output equal). At the end (b986aa0): every family in full, 11,279 scenarios, 0
not equal, 3 known (the null animation walk: anywhere 2, cave 1); ctest 57 of 57 and
render_fades; 34 of 34 reference scenarios; pictures 34 PASS, frames 34 PASS; MSVC
2022 (19.44) /W4 /WX clean (every target but the SDL app).

### Independent reviews after batch 5 (0a49a1e)

Two reviewers that were given the code and the goal, not these notes.

**Behaviour, `v0.1.1..main` (74 commits, about 19k lines, split by commit over seven readers).**
No change of behaviour found, in the classic game or in the modes the reference does not cover
(the widescreen simulation, the modern camera, interpolation, enhanced audio). Checked and equal:
the simulation profile and its `geo` invariant, the camera restructure, the signed fields, the
sound core and engine, the blitter merge, every merged duplicate, the `Sfx` values, pool-full
handling, the three inverted predicates, input, saves and settings (untouched), the traps. Seven
edges are equal for every value the shipped game produces but rest on an invariant:

1. `level_load.cpp:121`: a level whose tile graphics outlast its backdrop now stops the program
   where it used to load (a modded level). **Fixed in batch 6b:** the fill writes them again
   (`game_level_segment`).
2. `player_internal.hpp:24`: `facing < 0` where the original tests bit 7; every writer stores
   -1, 0 or 1.
3. `screens_common.cpp:270`: the morph's `|target - value| < 2` differs from the 8-bit wrapped
   difference only for 0 against 255; DAC values are 6-bit.
4. `screens_map.cpp:339`: `hex_digit_value` replaces `& 0Fh`; equal while the code alphabet is
   0-9, A-F and `-`.
5. The modern camera's `camera_px_x/y` wrap to 16 bits; the sum stays below 4,100.
6. Comparisons that became signed (`play_exit.cpp:91, 94, 229`, `screens_frontend.cpp:157`)
   compare values within 0..360.
7. `screens_frontend.cpp:130` stores `0xFFFF` into an `i16`.

**Readability, as a C++ game developer who knows no DOS.** The frame loop, the player's physics,
the camera and the creature update read well. Still in the way: the state and presentation
layers. Names that say the wrong thing (`update_follower_slots` is the weapon's hit test, the
"popup ring" is the dust trail, `update_effect_particles` handles the rope dots, "Alt" is the
glider, `boss_counter` is the gorilla's aggression); the end of a life signalled through three raw
bytes; the level flags tested as raw masks in six files and level numbers as literals;
present.hpp's routines returning `true` on failure (the carry flag) and described in the
original's labels; state grouped by reset time, the gorilla's split three ways, game state typed
in the asset layer; input bytes that hold FFh from the keyboard and 1 from the demo; register names
in comments, field offsets on every record field, dead code. Its ten proposals are batch 6.

### Batch 6a: names, present.hpp, comment residue

The readability review's names and comments; the field names and state types are batch 6b's.

- **The glossary in code** (14adf77, 983c1a9). The generated dispatch enums name what a handler
  does, with its original label as the comment (`TileHandler::Slippery1`, `CreatureHandler::Pouncer`,
  `PlayerStateHandler::GliderUp`; tools/tables_spec.py `HANDLER_NAMES`, a label without a name is an
  error). "Alt" tables are the glider's (`kGliderStateHandlers`, `kGliderPitchFrames`), the level-5
  parts the tree's (`kTreeBranchAPoses`, `kTreeBranchBPoses`, `kTreeFoliageFrames`, `TreePose`).
  One word each for the two things the code called child/entity: a live creature is a **creature**
  (`CreatureSlot`, `creature_at`, `alloc_creature`, `kSlotCreature0`, `CreatureHandler`,
  `kCreatureScripts`), its placed spawn point a **spawner** (`assets::Spawner`, `SpawnerParams`,
  `spawner_at`, `kSpawner*` flags, `SpawnerHandler`). Chosen because the glossary already used
  both words and the player sees creatures; "child" said how the original allocates them, "entity"
  said nothing. The attract scene's chasers and the game-over screen's decor took their own words.
  The rest of the glossary list (glider, lighter, pot/stove, pickup types, weapons) was already in
  code; the gorilla's parts are batch 6b's.
- **Routine names that say what they do** (3895dc4): `hit_with_weapons` (UpdateFollowerSlots),
  `update_dust`/`emit_dust` (UpdatePopupRing, EmitPlayerTrail: the dust puffs 35h..39h; `DustSlot`),
  `plot_rope_dots` (UpdateEffectParticles), `show_pickups_in_view` (BuildEffectDrawList) with the
  placed pickup `assets::Pickup` (EffectSource), `start_death_animation` (SkipScriptToMarker),
  `update_glider_pose` (UpdatePlayerRenderSlot), `rebase_pickup_and_platform_frames`
  (ScrollEffectSources); `kill_player` is TriggerPlayerRespawn and TriggerPlayerRespawnCore,
  one routine (the first only calls the second).
- **present.hpp** (5bedb18): every declaration says what it does in the game, then one
  `Original:` line; the definitions lead with their label the same way. `scroll_view_up/down/
  left/right` return true when the view moved and `redraw_tile_if_visible` true when it drew
  (they returned the carry flag); the follow camera, the modern camera and the cave pan test the
  positive sense.
- **Comment residue** (e661a88, e2753e8): no register names (AX, CF, CX, DI, DX, AH, ES) or data
  addresses in comments; records.hpp's field offsets are gone, STATE_MAP's "Record offsets"
  carries them (now with the screen slot bodies). level_records.hpp keeps its per-kind offsets:
  STATE_MAP points there for them, and the file is batch 6b's.
- **Dead code** (edb0475): `test_hitbox_overlap_inset` and `get_facing_front_x` (no caller in the
  original either) and the frame-metrics lookup only they used; ROUTINE_MAP says "not kept".
- **Frame E5h** (1a06bec): looked at in the generated scenario `cell_0b_17_l_w2` (level 0, a
  breakable wall struck with the axe): the wall's last hit throws four "EXTRA!" signs, the score
  popups' word sprite, which rise toward the attacker and fall through the scenery with the
  rubble. Named `kExtraSignFrame`; recon items-and-scoring.md 2 calls it rock debris. The rubble
  frames are grey stone chips (12Ch, levels 6 and 7), brown ones (132h, level 3), yellow stars
  (134h) and red stars (136h, level 8): `kGreyChipFrame`, `kBrownChipFrame`, `kYellowStarFrame`,
  `kRedStarFrame`. The bone bursts spell `kFrameDrawn | kBonesFrame` (`kBonesBurstFrame` hid the
  flag). `ScreenTextCell::character`, `returns_after_death` and the weapon pickup mapping were
  already done before this batch.

Generated files regenerated with their generators (tables, TABLE_MAP, STATE_MAP, ROUTINE_MAP;
`check_state_map.py`: 521 labels, 0 problems). Native trace text unchanged (the trace's trap
texts name the new routines only where a trap fires, and none does).

Gate after each commit (build, ctest 57 of 57, 34 of 34, sample 20: 564 scenarios, 0 not equal,
anywhere 33 equal and 1 known). At the end (e2753e8): every family in full, 11,279 scenarios, 0 not equal, 3 known
(the null animation walk: anywhere 2, cave 1); ctest 57 of 57 and render_fades; 34 of 34
reference scenarios; pictures 34 PASS, frames 34 PASS; MSVC 2022 (19.44) /W4 /WX clean (every
target but the SDL app).

### Batch 6b: the state's types, the ends of a life, the levels by name

From the readability review: state grouped by what it belongs to, signals and flags with names,
the level numbers named, two long routines split. Ten commits (07fd277..e80d69b), then the merge
of batch 6a and the field renames 6a asked for.

- **LevelFlags** (assets/level_records.hpp) names its three bits from their uses: bit 0 the close
  vertical follow of a standing hero (camera.cpp; the same bit stops a hard landing from
  bouncing), bit 1 no horizontal follow, bit 2 the sinking view (the camera keeps sinking, and a
  hero above the view is out of it); `descent_over()` and `end_descent()` are the tower's
  `& FEh` and `&= 1`. The raw masks in six files and the renderer's copy are gone.
- **The levels by name** (game/levels.hpp), from their use and the pictures: the gorilla (2, its
  second part 13), the night forest (3), the tower (5), the snow level (6, its second part 15),
  the ice cave (7), the gorilla's castle (8, the first expert-only level), the minotaur (9), the
  final run (14); `on_world_map` replaces the two private `kFirstBonusLevel`s.
- **PerLifeBlock** is grouped by subsystem (PlayerLife, CameraFollow, ScreenShake, Lights,
  BonusReward, LifeOutcome, FrameClock, WorldLife); the gorilla's BossCounter, BossVelX/Y and
  BossAnimLatch are `BossWorkspace::fight` (aggression, vel_x/y, anim_latch). `reset_life_block`
  resets both at the moment ResetLevelState clears the block.
- **The ends of a life and a level**: `GameEnd` (EndSignal: GameOver 01h, Ending FFh), `LevelEnd`
  (LevelEndMode: Exit 01h, Warp FFh; UpdateLevelState takes any value above Exit as a warp, and
  still does), `RespawnCountdown` (RespawnState: start at 2, tick, due at 1; F1's step wraps 0 to
  FFh as the original's `dec`). `GroundContact` (AirborneFlag; SetPlayerAirborne keeps its OR, so
  a hero who lands and is lifted in the same pass still holds 03h), `FollowDir` (HScrollDir).
- **bool** where only the truth is read: `has_glider`, `on_platform`, the lights' three flags,
  `BonusReward::complete`. The game writes 0 and 1 only, and the verification pokes only 1.
- **Input**: the six inputs are `bool` with an `InputSource` set by each poll; `held_byte()` gives
  the original's byte (FFh from the key table, 01h from the demo log) for the trace and for the
  per-life `horizontal_input_held` / `vertical_input_held`, which stay bytes because the source
  can change between the poll that wrote them and the trace that prints them (a demo's last frame,
  then the front end, with no per-life reset in between). Nothing pokes the inputs; their trace
  labels became read-only.
- **The gorilla**: `run_gorilla_state` is one function per state over a `GorillaFrame` (the values
  the dispatch reads as the frame begins). **The level exit**: `step_level_exit` is one function
  per stage. **F1/F2** are `life_keys_end_frame` (input.cpp), called by the frame loop right
  after `update_player_begin` hides the sprite: the same tick and order.
- **role_of(slot)** (records.hpp): one decoder of a slot's role and index, the widescreen
  extension included, used by `RenderSlots::header`, the presenter's `slot_object`,
  `pool_record` and `is_draw_list_slot`.
- **The level segment** holds TileIndexTable and the planar file graphics again (review finding 1
  below): a level whose graphics outlast the backdrop loads as before batch 4 instead of
  stopping. `game_level_segment` synthesises one (1,280 graphic bytes past the backdrop) and
  compares the whole segment with the fill before batch 4.
- **Leftovers**: `level_start_x/y`, `TreePose` x/y (tables_spec.py, regenerated), the intro's
  `hop_vel`, the orbiters' `dy`, the iris centre are signed; STATE_MAP and ROUTINE_MAP are
  regenerated.
- **Field names after batch 6a's words** (the merge): `RenderSlots::creatures` (and
  `wide.creatures`; was `children`), `slots.dust` (`trail`), `life.dust_head` (PopupRingHead),
  `live.spawners` (`entities`), `live.pickups` (`effect_sources`), the tree's `tree_*` fields
  (`level5_*`, BossWorkspace::level5), and the platforms: `assets::Platform` / `live.platforms`
  (TerrainEntity), `FallingPlatform` / `MovingPlatform` (TerrainFalling / TerrainDirectional),
  `kPlatformCount`, `kPlatformFree` / `kPlatformRidden` / `kPlatformAlways`. The per-kind
  spawner parameters take the glossary's kind names: `KindDropper`, `KindPassive`,
  `KindRopeBob`, `KindRopeWalker`, `KindPendulum`, `KindPouncer`, `KindWanderer`, `KindDiver`,
  `KindHopper`, `KindPatroller`, `KindCharger`, `KindAmbusher`, `KindRoller` (the names of
  `CreatureHandler`). The `level5` member and `Level5State` keep their name (the level's
  workspace, as `level9`); the trace labels (Level5Phase, PopupRingHead) are the original's.

Looked at and left:

- **`GameState::live` stays an `assets::LevelBlock`.** The game changes the loaded records in
  place: a spawner's timer, its retirement, its parameters, its flags (busy and climbing are set
  and cleared, kEntFall is cleared, and placement replaces the loaded flags wholesale), the
  triggers, the cell changes, the gorilla's record; the template restores all of it at every
  life, and the trace prints the records in the original layout. The loaded bytes are the
  block's first state, not a part of it that stays, so there is nothing to separate; state.hpp
  says so.
- **`glider_pitch` (AltMomentumStep) is never reset, as in the original.** The reference writes
  it in three places only (c/player.c:178 and :187, the climb and the dive; c/level.c:317,
  UpdatePlayerRenderSlot's return to level flight), none of them a reset; its image byte is 03h
  and game-state.md 4.3 lists it among the variables outside every reset. The code does the same.
- Register-named state: none is left (the screens' fades and pictures, FlowEvent and the flow
  state were renamed before this batch); tools/headless/main.cpp prints `levelend ax=%04X`, the
  reference trace's marker text, which the comparison reads.
- Duplicates the review listed were gone already: `child_render_slot`/`owner_of`, the hit-burst
  frame (`kBonesBurstFrame`, once), the slope rule (`surface_depth`, shared).
- `update_popup_ring` is batch 6a's `update_dust`; F1's call is `kill_player`.

Verification. Gate after each commit (sample 20: 564 scenarios, 0 not equal, anywhere 33 equal
and 1 known; ctest 57 of 57, 58 with the new test), and the two probes of batch 5 (simulation and
modes) with the output of wide_sim (sim 480/640, pools, geometry, regions, progression 480/640),
cave_edge, modern_camera and scene_coverage, equal to the baseline (9d7bc80) after every commit.
After the merge with batch 6a (9dcd747) the gate again (58 of 58, 34 of 34, 564 scenarios, 0
not equal) and the probes equal to the baseline. At the end, on the merged result: every family
in full, 11,279 scenarios, 0 not equal, 3 known (the null animation walk: anywhere 2, cave 1);
render_fades passes; pictures 34 PASS, frames 34 PASS; MSVC 2022 (19.44) /W4 /WX clean (every
target but the SDL app).

### Batch 7: the player's state, the slots' identity, one rule each

From the second readability review: one type for what the hero is doing, every render slot's
identity through one writer, the rules that had two copies in one place, the residue. Eight
commits (21b016b..ebe17be).

- **PlayerAnim** (records.hpp): one `enum class` for the player state and the animation ids,
  which are the same number in the original (the state picks the handler, the script and the
  key the script runs under): Idle .. Hurt (00h..08h), the handlers' OutOfBreath, IdleFidget,
  Skid, LookAround (10h..13h), GliderScripts (20h) and Restart (FFh). `current_anim_id` and
  `sub_anim_key` are typed by it; `index_of` gives the table index, `glider_script(state)` the
  glider's script, `speed_key` the run speed's key (its quirk comment kept). The private
  `kAnim*` / `kState*` copies of five files are gone, and `kCrouchWalkSpeed` is player.hpp's.
- **Slot 0 is the player's overlay**: `PlayerOverlaySlot`, `slots.overlay`, `kSlotOverlay`,
  `SlotRole::Overlay`, `set_player_overlay` / `place_player_overlay` (was AttackSlot and
  `slots.attack`: the slot also holds the glider's upper half). player.hpp opens with where the
  player's state lives (slots.player, slots.overlay, slots.projectiles, per_life.player,
  life.energy, game, session.glider_pitch).
- **Render-slot identity** (present.hpp): every free goes through `free_render_slot`, every fill
  through `hand_out_render_slot` (a new owner: always a new generation) or
  `show_in_render_slot` (a new generation when a free slot fills or the owner changes). The rock,
  the chandelier, the popups, the bursts, the dust, the pickups and the platforms use them. The
  skips are named where they stay: `free_creature_slot` bumps when the slot is free already (a
  dropper culled, then retired: both reach it), the pickup contact's deferred free, level 5's
  fill-terrain reset. In a build without NDEBUG `check_slot_identities` (called once per sprite
  pass) aborts when a slot was freed or filled between two consecutive passes without a new
  generation; its snapshot is a thread_local map in present_sprites.cpp, not a GameState member,
  so the state's layout is the same in every build. Checked by mutation: a `set_slot_frame` that
  does not bump on free aborts wide_sim_480/640 and scene_coverage at once.
- **One rule each**: `spawner_active(state, spawner)` and `spawns_from_camera_window(kind)`
  (objects.hpp) for update_objects and the margin capture; `scatter_player_energy(g, hearts)`
  takes the hearts it scatters and says whether it did (the skull zeroes them only then); the
  rock and chandelier frames, positions and lifetimes, the bones' height (48) and speeds, the hurt
  state's 22 frames (`kHurtBlink / 2`) once each.
- **Where things belong**: `camera_px_x/y` for the Scene's camera and the sound pan; one
  `kViewWidth` (scene.hpp; `kClassicViewWidth` is it); GridDirtyFlag and AnimVisibleFlag are the
  tile renderer's summaries of the view (`PresentState::overlay_tiles_in_view`,
  `animated_tiles_in_view`; they were in Camera); the display's blanking and pel pan are
  `VideoState::display_blanked` / `ring_pixel_pan`, beside the DAC (they were in FrontendState).
- **Enums**: NestedKind merged into SequenceKind (flow_state.hpp; the trace's and the corpus's
  order); `LevelRestart { EnterLevel, FrontEnd }` for restart_value; the front-end machines'
  phases are `enum class`es in screen_state.hpp (the screens' unscoped constants were their
  values), and SequenceMachine split into TextPageMachine, PictureWaitMachine and
  IntroPictureMachine by what they run.
- **The score is one u32** (`GameProgress::score`, ScoreHigh:ScoreLow): `add_score` is a plain
  add (it wraps at 2^32 as the add/adc did), the HUD formats the u32, and its cache invalidates
  only the high word as the original does. The trace writer, the headless and self-test prints
  and the tests split it back into the two words.
- **Residue**: the body frames 0Ah (the idle fist), 0Ch / 0Dh (falling, falling long) and 15h
  (the crouch walk) are named in records.hpp (the ceiling bump's exceptions, GameOverPath's frame,
  the hard landing, which keeps the falling body); `kLandingBounceSpeed` is i16, the quake shake
  is `kQuakeShake`; `dispatch_upper_body_side_tile` (was `dispatch_side_tile_class24`); the
  platform's ridden/always bits by name in the margin capture; `boss_mirrored` is a bool and
  `boss_op_byte`, Level5State and Level9State are commented; the "carry set" comments, the
  dangling BridgeDipTile line and the "dead zone" (it is the close vertical follow) are gone; the
  creature traps say creature.
- **The map's memory**: `fill_map_memory` and `decode_picture_into_map_memory` (were
  `fill_level_segment` / `decode_picture_into_level_segment`); the level segment stays in their
  comments.

Looked at and left:

- **The energy scatter's byte-wise count is not the sum.** Pieces keep counting past 5 at full
  energy, so `hearts * 6 + pieces` in 8 bits is not what the original adds; the loop stays and
  its quirk comment now says why.
- **The slow-tick counter stays two words.** Every reader compares the low word only (the idle
  fidget, the menu's idle timeout, the game-over timeout) and the game-over screen clears only
  the low word: one u32 would need `& 0xFFFF` at each of them.
- **No accessor for the hearts and pieces together**: only the scatter and the HUD read both.
- **The tree's leaves** (L5Projectile) are records, not render slots: the identity rules do not
  apply to them.
- `boss_op_byte` stays the op byte, not pose flags: the trace prints the whole byte, and only its
  lowered bit is read (boss_pose.cpp).

Verification. Gate after each commit (sample 20: build, ctest 58 of 58, run_all 34 of 34, 564
scenarios, 0 not equal, anywhere 33 equal and 1 known), and the probes of batch 6b (simulation,
modes, wide_sim, cave_edge, modern_camera, scene_coverage) equal to the baseline (a7a8458) after
every commit; the simulation probe hashes the slot ids with their generations, so every bump the
identity writers make is the one the code made before. A build without NDEBUG (the identity check
on) passes ctest 59 of 59. At the end: every family in full, 11,279 scenarios, 0 not equal, 3 known
(anywhere 2, cave 1, as before); render_fades passes; pictures 34 PASS, frames 34 PASS; MSVC 2022
(19.44) /W4 /WX clean (every target but the SDL app). Two comments changed after the sweep (a
pickup's and a free dust puff's), and the gate ran again on the final commit.

### Batch 8: one home per rule

From a third, independent readability review of main: every finding was checked in the code
first. Eight commits (f5c42e3..b3d6f65).

- **The hero's health** (f5c42e3): `PlayerHealth` (`per_life.health`: `hearts`, `pieces`) with
  its numbers once: `kFullHearts` 3, `kPiecesPerHeart` 6 (food per heart, bones per heart in the
  scatter) and `kPiecesOfBrokenHeart` 5, the drain's refill: a heart broken into its six pieces
  less the one the drain takes. That is the 5 against 6 of the review: one rule, not two numbers.
  `below_zero` names the signed-byte test. The resets stay where they were (the per-life clear,
  then hearts = 3 in reset_level_state; kill_player zeroes the hearts only); the struct's comment
  says so. The unused `reset_level_scalars` (a copy of reset_level_state's tail) is gone; the HUD's
  pips read `kFullHearts`.
- **Random generators and the wind** (e342e21): `next_wind_random` / `step_random_seed` are
  game/random.{hpp,cpp}. The wind script's step is `step_wind` (game/wind.{hpp,cpp}), split from
  UpdateWindAndFlakes and called at the same point, right before `update_snow` (the three callers,
  frame, bounce and cave frame, call the two in turn); an entry is a `WindEntry` view (start frame,
  step, limit, the next entry's start) instead of `script[entry + 1/2/3]`; ScriptPointer and
  ScriptFrameCounter are `life.wind.entry` / `life.wind.frames`.
- **The tree's fight** (d195ae2): `TreePhase` (Foliage, BranchB, BranchA, Defeated; still a
  word) and `Level5State::tree_defeated()` for the two bare `== 3`; `start_tree_fight`
  (boss_level5.cpp) holds the fight's start values and the original's FFh fill of the platform
  slots 91..96 (`fill_platform_slots`, was state.hpp's `level5_fill_terrain_slots`) with its
  generation bumps, in the same order. The start's `&= 0xFF00` writes the whole word: the high
  byte is never non-zero (the image's 0; only the start and the 0..3 increment write the word;
  the scenarios poke 1 and 2). L5Projectile is `TreeLeaf` (`life.tree_leaves`): the leaf drop is
  its only writer (frame 1B3h); the "L5 mirror" slots are the leaves' (`kSlotLeaf0`,
  `SlotRole::Leaf`).
- **Camera position and the view's size** (2d32acc): `Camera::col_byte` / `row_byte` for the byte
  reads, `col_px` / `row_px` for the tile position in pixels. The flies' missing fine scroll is
  the original's (recon c/level.c UpdateFireflies subtracts `CameraRow << 4` alone,
  UpdateEffectParticles also the signed FineScroll): a quirk note at the flies. `kViewColumns` 20
  and `kViewRows` 11 (scene.hpp) and the ring as the view plus one row (`kPaintRows`) replace the
  20 of the player's right edge, the 11 of the camera band, present_tiles.cpp's own `kViewRows`,
  the ViewGeometry defaults and the map's last camera column; the secret's ring test reads
  `kRingColumns` / `kRingRows`. The side scan's 9 px is not a view size but the hero's leading
  edge (`kSideScanReach`); the upper-body side classes are `kSideClassDeadly` and
  `kSideClassGroundAlias`.
- **Never-reset values, masks, level rules** (8731b9f): `bridge_dip_cell` and `glider_pitch` are
  quirks at field and use (game-state.md 4.3 lists both as never reset). A bridge dipped when a
  level ends stays recorded, and the first ground contact of the next level steps that cell back in
  the new map while the id below its new tile carries the dip flag; the glider's tilt carries to
  the next glider. `kTileFlagAnimStart` for `& 0x80`; the two low-byte frame compares say why the
  low byte is the frame. game/levels.hpp: `level_after_exit`, `keeps_half_of_previous_totals` (a
  level above 10: the quirk that bonus room 10 is not, items-and-scoring.md 7),
  `doubles_percent_totals`, `has_warp_entry` / `kNoWarpEntry`, `warp_destination`,
  `warp_return_level` (the R11 scan).
- **AnimKey** (a1d5f71): CurrentAnimId holds a state, an animation id or a speed. `AnimKey` holds
  the byte; a `PlayerAnim` converts to it implicitly, a speed only through `AnimKey::speed`, and
  nothing converts back. `speed_key` is gone. SubAnimKey stays a PlayerAnim (only the idle
  variations' ids go there).
- **The slot identity check in the release build's tests** (da4ef96): `check_slot_identities` is
  always compiled and switched by `set_slot_identity_check` (on without NDEBUG, off in Release
  until a test turns it on). The corpus replay, wide_sim (every mode) and scene_coverage turn it
  on, so ctest fails in the release build when a frame write frees or fills a slot without a new
  generation. Chosen over encapsulating the 51 frame writes (most keep the occupancy and are hot)
  and over a second, debug-built copy of the game library (build time): the writes are unchanged,
  and an unchecked game pays one relaxed atomic load per sprite pass. Checked by mutation: a
  `set_slot_frame` that does not bump on free fails wide_sim, scene_coverage and the corpus at once
  in the release build.
- **Cosmetic** (b3d6f65): the index fields lose their `_ptr` (`anim_cursor`, `boss_anim_request`,
  `level9_script`, `vscroll_step_table`, `tile_anim_phase`); `boss_state_timer`, `boss_dist_x`,
  `boss_hit_tick` are commented; StateFrameCounter, UnusedCountdown, VerticalInputHeld and
  BonusCompleteFlag are `TraceOnlyLife` (`per_life.trace_only`), labelled as kept for the trace.

Looked at and left:

- **The quirks of the never-reset values are not DEVIATIONS entries**: that file lists where this
  program differs from the original, and these are the original's behaviour, kept. They are
  `quirk:` notes at the field and the use, as every other kept quirk.
- **The five upper-body and side classes stay in player_collision.cpp**: only its dispatch reads
  them.
- **`dispatch_player_state`'s key stays a PlayerAnim**: it is always the state; only the attack
  handler, which also runs under the current key, takes an AnimKey.
- **No hearts-and-pieces accessor beyond the struct**: the scatter and the HUD read the two fields
  of one struct now.

Verification. Gate after every commit (sample 20: build, ctest 58 of 58, run_all 34 of 34, 564
scenarios, 0 not equal, anywhere 33 equal and 1 known), and the probes of batch 7 equal to the
baseline (2201b89) after every commit; the simulation probe now also hashes, every tick, the
slot generations, every render slot's header, the hearts and pieces, the wind's entry, clock,
strength, flakes and generator, the tree's fields and leaves, the flies, the bridge cell, the
glider's pitch, the animation keys and cursor, the item total, the levels and the life's outcome.
At b3d6f65: the full sweep (11,279 scenarios, 0 not equal; anywhere 694 equal and 2 known, cave
263 equal and 1 known), render_fades, run_all `--pictures` and `--frames` (34 of 34 each), MSVC
/W4 /WX (build without the app, no warning), a build without NDEBUG (ctest 59 of 59, the identity
check on everywhere), `check_state_map.py` 0 problems with STATE_MAP and ROUTINE_MAP regenerated.

## Historical dependencies kept

What of the original machine is still modelled after batches 4 and 5, where, and why it stays.

- **Key identities are PC set-1 scan codes** (`core/keys.hpp`, `game/input.cpp`). The key table,
  the input mapping, the cheat and code-entry keys and the demo's "any key" are defined on them;
  the platform layer maps a physical key to its identity. Not hardware emulation: no break codes,
  E0 prefixes or typematic timing.
- **The VGA DAC as last programmed** (`VideoState::dac`, the BIOS palettes of `bios_mode_set`).
  The fades read the DAC back and the mode set leaves the BIOS's colours, so the pictures show them.
- **The display's blanking and pixel pan** (`VideoState::display_blanked`, `ring_pixel_pan`):
  the picture is black while the original has the video output off, and the map screens' ring is
  shifted by the pan register's last value (its first frame keeps the old one).
- **The CRTC start in the map screens' ring** (`screen_start_offset`, `prev_screen_start_offset`)
  and the screens' retrace counters (`writes_since_retrace`, `hold`, the fade groups): they place
  and pace what the screens show.
- **Page offsets for HUD placement** (`present_hud.cpp`, `tables::kBonusLetterPositions`): 40 bytes
  a line, a glyph advance of 2 bytes, and a run that reaches the right edge wraps into the next
  pixel line. The offsets are the original's placement rule (the BONUS letter table is one).
- **The ring's byte arithmetic** (`PresentState::backdrop_cursor`, the column walk's quirk in
  `present_tiles.cpp`): the backdrop origin of a restored cell comes from it, so the picture
  shows it.
- **The level segment** (`level_load.cpp`, `LevelState::map`): the map, the backdrop decoded over
  the rest and the state block's tail where it survives, because a read below the map's last row
  sees them (and the row above the map is the segment's end: DEVIATIONS "Cells above the map").
  TileIndexTable and the planar tile graphics are written too (batch 6b; the backdrop covers
  them in every shipped level).
- **Reads past tables** (`game/original_layout.hpp`): each named, bounded and documented there.
- **The sound core's data segment** (`src/audio/core`): the PCM must stay bit-identical and its
  quirks depend on the layout (`audio/core/quirks.hpp`). Not touched by these batches.

## Findings for later batches

Collected from the batch reports; each has a file:line and evidence in the report it came from.

- **Left by batch 2** (signed fields): done in batch 6b (`level_start_x/y`, `Level5Pose` x/y,
  `hop_vel`, `GameOverItemBody::dy`, `iris_center_x/y`; STATE_MAP regenerated).
  `PlayerSlot::vel_x_high()/vel_y_high()` are gone (checked after batch 8).
  `KindWanderer::replan` became `i8` too (its one test is signed).
- **Written, never read** (remove once the trace writer stops printing them): grouped in batch 8
  as `TraceOnlyLife` (`vertical_input_held`, `unused_countdown`, `state_frame_counter`,
  `bonus_complete`). Recomputed before every use, so a local: `horizontal_input_held`.
- **Reads into neighbouring original data, now each in one named function** (done in batch 4,
  game/original_layout.hpp):
  `null_record_x`, `frame_height_as_read` (past the frame-height table), `player_anim_cursor_low_byte`
  (the script heap's address), `leftover_y_offset` and the throw's tail, `tile_flags_wide` (below
  tile 0). The sound core's: the loop-end store at the instrument index, the volume-table read past
  its row, the order read past the table, the mixer's spill into the next buffer
  (`audio/core/quirks.hpp`, tested by `audio_faithful_quirks`).
- **Quirk missing from the specification:** the foot row reaches the map through a byte swap, so
  with Y in 0..15 the foot cell is column - 1 of row 0 (player_collision.cpp; recon c/player.c:313).
- **Build:** `PRE2_RECON_DIR` defaults to `../pre2_recon` relative to the source folder, so a
  worktree silently skips `audio_parity` unless it is given.
- `fine_scroll` is read signed by the rope dots and unsigned elsewhere (differs only at >= 128,
  inside `scroll_view_up`). `level5_phase` and `level9_boss_energy` must stay 16-bit (only their
  low byte is changed).
- ~~**Register-named state**~~: none left (batch 6b checked); tools/headless/main.cpp:425 keeps
  the reference trace's marker text `levelend ax=`.
- ~~**present.hpp** still carries 35 `cs:` addresses in its comments~~ (done in batch 6a).
- **Kept only for the trace** (batch 3): the scratch words `effect_origin_x/y`, `effect_frame`,
  `landing_flag`, `landing_depth`, `script_frame_flags`, `last_spawned_child` are written where the
  original writes them and read by nothing but the trace writer (game/state.hpp `Scratch`);
  `FollowerOverlapMode` is printed as 0 (tools/headless/ds_image.cpp). They go when the trace stops
  printing them. (`shake_offset_bytes` and `hud_dirty_count`: done in batch 5.)
- **Pickup 2Ch** is the axe and also `kLastBonusLetterRange` (pickups.hpp): the weapon test comes
  first, so the bonus-letter range really ends at 2Bh.
- **Names the sprites settled** (docs/GLOSSARY.md): the exit item is a lighter (code: `key`); the
  end-of-level props are a pot (62h, code `kPropLid`) on a stove (64h, code `kPropPot`) with its
  flame; the gorilla's parts are its body, head, guarding arm and striking arm (code `kMiddlePart`,
  `kWeakPart`, `kGuardPart`, `kStrikePart`). To rename in the next batch that touches them. (The
  lighter, pot and stove: done before batch 6a; the gorilla: done before batch 6b, which checked.)
- **Reconstruction errors found:** frontend.md:217 masks the script with 1Fh, the code uses 1FFFh;
  c/level.c:597 says the death bounce moves away from the view centre, it moves toward it.
- **The vertical scroll step** reads past its table for distances >= 132 (fine into coarse, coarse
  into JumpArcVelTable) and before it for negative ones (the pointer's own bytes, then frame
  hot-spot pairs). Only those two pointer bytes depend on the address 78C6h (batch 4).
- **Apply the glossary in code** (done in batch 6a; the gorilla's parts and the field names in
  batch 6b): `vehicle` -> `glider`, `kAnimGlance` ->
  `kAnimIdleFidget`, `key` -> `lighter`, `kPropLid`/`kPropPot` -> pot/stove, `kMiddlePart`/`kWeakPart`/
  `kGuardPart`/`kStrikePart` -> body/head/guard arm/strike arm, tree parts A/B/C -> branches and
  foliage, the pickup types by their sprites (skull, grenade, bomb, light switch, water tap,
  utensils), the weapons club/hammer/axe/double axe.
- ~~**Open: frame E5h.**~~ Settled in batch 6a: the wall really throws "EXTRA!" signs
  (`kExtraSignFrame`).
- ~~**Effects/level findings**~~ (all settled, checked after batch 8): the score is one `u32`
  with one `add_score` (batch 7); `tile_of`/`cell_at` have one home; `enemy_transform_timer` has
  one byte read, the event flags' quirk in objects.cpp, and its comment says so; ROUTINE_MAP's
  first column is the reconstruction's routine names, and `terrain_directional`/`terrain_falling`
  map to `update_moving_platform`/`update_falling_platform`.
- **Creatures findings:** `kEntClimbing` (80h)
  also means "dies keeping its terrain response" for kinds that cannot climb. Scratch that is a
  local: `script_frame_flags`, `last_spawned_child`. Duplicates: `child_render_slot`/`owner_of`
  copied in effects_internal.hpp; the hit-burst frame word 2046h twice (now `kFrameDrawn | kBonesFrame`, batch 6a); the slope-height rule in
  player_collision.cpp and `child_slope_offset`. (The duplicates: gone, checked in batch 6b; the
  modern-mode branches: done in batch 5.)
- **Flies, not fireflies** (59abec0): blues calls them flies (`fly_t`); the owner agreed. Blues
  removes the flies when the water tap is taken; the original only makes them flee for a while.
- **Copies left:** the PNG writer and crc32 in src/shell/png.cpp, tools/headless/png.hpp, three
  probes and tests/render/fade_test.cpp; ~~`ScreenTextCell::ch`~~ is `character` (done before batch 6a). The screens.cpp blitter copy is gone (batch 2a).
- ~~**STATE_MAP shows the old types**~~ (regenerated in batch 6b; the u16 positions
  `level_start_x/y`, `TreePose` x/y, `hop_vel`, `GameOverItemBody::dy` and `iris_center_x/y` are
  signed since batch 6b; `IntroSpriteBody::facing` was a bool already).
- **Still bare after the naming pass:** ~~`returns_after_death` and the pickup-to-weapon literals~~
  (both use `pickup::` names, done before batch 6a); the behaviour
  corpus labels (`fly`, `key_items`, "wings taken") are recorded test data and keep their words.

## After the phase: the faults that no test noticed

102 of the last mutation sample's 300 faults survived the corpus. Each was tried against the other
checks: the long scenarios, their pictures, a sample of the sweep, and ctest with the game data. 45
are caught there; 57 got past everything. Read one by one:

- **Ten were rules of the game that no case met.** Each now has one, recorded from the reference (new
  families `boss_zero`, `boss_calm`, `wind`, `restart`, `carry`, `flee`; three cases that the sweep
  already made): a gorilla left with exactly 0 energy, one that calms down, the wind's cadence and
  start, the count of secrets on entering a level, the first pickup record at a restart, the limit
  speed of a hard landing, a rope walker landing at the hero's very X, and the two distances at which
  the wandering bird flees. All equal, as before: the rules were right, the tests were blind.
- **Two looked like dead code and were not.** The skull and the grenade retire their pickup and then show
  a popup, which retires it too, but only when one of the 16 popup records is free. The original has
  both steps. `runtime_pickup_popups` holds this; the comment in effects_contacts.cpp says why.
- **One was in the start-up**: the demo log's bit for "left". `runtime_startup` checks the four
  directions' bits, and that the menu follows the late-year page; `fe_late_year` compares that start with the
  reference (dates from 1996 on were never compared before).
- **One was redundant**: `level_state_ran_sequence` was always true where it was read. Removed.
- **The rest (43) change nothing a case could show**: ten in the modern modes' own code and the
  trace's fields, which `mutate.py` no longer samples (its filter knew the names in lower case only);
  33 in values that are overwritten, limits the shipped levels never reach (a cave in record 0, a
  boss with 76 energy), what only pictures or sound show, and the widescreen branches.

On the 279 faults of the same sample that are left after the filter, the corpus noticed 195 before and
206 now, and none that it noticed before is lost: `record.py` now keeps every case it has and only adds
(`--fresh` chooses anew). The 459 old cases came out of the reference unchanged.

Verification: the gate (build, ctest 65 of 65: one per corpus file, so six more, and the new
program; 35 of 35 scenarios; sample 20: 582 scenarios, 0 not equal); the 343 new scenarios in full, all
equal; pictures 35 PASS, frames 35 PASS; render_fades; MSVC /W4 /WX. The whole sweep was not repeated:
the only change to the engine's code is the removed flag.
