# Modernization

The engine started as a faithful translation of the reconstructed original program. Its behaviour
is the game's; its form still carries the original's machine: register-named variables, 8- and
16-bit wrap-around helpers, data-segment offsets in comments, sentinel values, scratch fields.
This phase removes that form while the behaviour stays exactly the same. It is the working record
of that phase: read it before continuing the work, and update it with every batch.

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
3. the corpus (`ctest -L behaviour`, 459 recorded cases, no reference needed);
4. the 34 reference scenarios (`tools/headless/run_all.py`: whole state, tick by tick);
5. a sample of the 11,279 generated scenarios, or every scenario of the families the batch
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
| asmcmt | comments that narrate instructions (`xchg dl, dh`, `sar ax`) |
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

## Inventory

Ordered by what a reader gains, then by risk. Status is kept current.

| # | Finding | Where | Risk | Plan | Status |
|---|---|---|---|---|---|
| 1 | Register-named locals, instruction comments, original addresses in code | all of `game`, `runtime`; some `render`, `assets`, `app` | low (local; the gate covers it) | batch 1: six file groups in parallel (objects; player and input; presentation; effects and level; bosses, camera, sound, pools; runtime); render, assets, app after | done (batch 1, 2a, naming pass) |
| 2 | Positions and speeds stored as `u16`, so every use is cast back to signed (`s16`, `sar16`) | `records.hpp`, `state.hpp`, all users | medium: unsigned compares and logical shifts must stay where the original made them | batch 2: one record type at a time | done (19cc597) |
| 3 | Pool allocation answers in mixed conventions (bool inverted, sentinel index, output parameter) | `pools.cpp`, `effects_pools.cpp`, `objects_spawn.cpp` | medium: first-free order and exhaustion are behaviour | batch 3 | done (1175a6f) |
| 4 | Sentinels `0xFFFF`, `0x55AA`, `0xAA` as "nothing" | state defaults, pools | medium: some are read as data by quirks | batch 3, case by case | done (dcd7921) |
| 5 | Reads past the end of a table into the original's neighbouring data (vertical camera step table, `0x78C6`; the null record word `0x5651`) | `camera.cpp`, `state.hpp` `null_record_x` | high: reachable in play | batch 4: a bounded, named compatibility function each | open |
| 6 | Scan-code key identities, joystick calibration state, VGA-related fields | `core/keys.hpp`, `input.cpp`, `state.hpp` | low to medium | batch 4 | open |
| 7 | Modern-mode branches inside gameplay routines (widescreen simulation widths, modern camera) | `game/*` | medium | batch 5: one policy place | open |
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

## Findings for later batches

Collected from the batch reports; each has a file:line and evidence in the report it came from.

- **Left by batch 2** (signed fields): `level_start_x/y` (assets/level_records.hpp:41) and the
  generated `Level5Pose` x/y (game/tables/boss.hpp:106) are still `u16` though they hold
  positions; `IntroSpriteBody::facing/hop_vel` and `GameOverItemBody::dy` (game/screen_state.hpp)
  and `iris_center_x/y` (game/flow_state.hpp:152) likewise. tools/state_map/gen_state_map.py still
  gives the retyped fields as `u16` (PlayerX, PlayerVelX, PlayerFacing "1 or FFFFh", ShakeRows,
  PlatformDeltaX/Y, LastLandY, VScrollTargetRow, the boss slots...), so STATE_MAP.md shows the old
  types. `PlayerSlot::vel_x_high()/vel_y_high()` have no reader in code (records.hpp:109).
  `KindWanderer::replan` became `i8` too (its one test is signed).
- **Written, never read** (remove once the trace writer stops printing them):
  `vertical_input_held`, `unused_countdown`, `state_frame_counter`. Recomputed before every use, so
  a local: `horizontal_input_held`.
- **Reads into neighbouring original data, now each in one named function** (batch 4):
  `null_record_x`, `frame_height_as_read` (past the frame-height table), `player_anim_cursor_low_byte`
  (the script heap's address), `leftover_y_offset` and the throw's tail, `tile_flags_wide` (below
  tile 0). The sound core's: the loop-end store at the instrument index, the volume-table read past
  its row, the order read past the table, the mixer's spill into the next buffer
  (`audio/core/quirks.hpp`, tested by `audio_faithful_quirks`).
- **Quirk missing from the specification:** the foot row reaches the map through a byte swap, so
  with Y in 0..15 the foot cell is column - 1 of row 0 (player_collision.cpp; recon c/player.c:313).
- **Duplicated:** the tile flag constants in assets/level.hpp and assets/level_records.hpp.
- **Build:** `PRE2_RECON_DIR` defaults to `../pre2_recon` relative to the source folder, so a
  worktree silently skips `audio_parity` unless it is given.
- `fine_scroll` is read signed by the rope dots and unsigned elsewhere (differs only at >= 128,
  inside `scroll_view_up`). `level5_phase` and `level9_boss_energy` must stay 16-bit (only their
  low byte is changed).
- **Register-named state** in `game/screen_state.hpp` (FadeIn `bl/bh/bp`, FadeOut `bp`, Present
  `bl/bp`, Mode13Picture `bx`, IntroScene `bp`), `FlowEvent::ax` (and tools/headless/main.cpp:425),
  `PlayFlowState::restart_ax`, `cell.ch`.
- **present.hpp** still carries 35 `cs:` addresses in its comments; its routines have callers in
  every module, so no area agent owned it.
- **Kept only for the trace** (batch 3): the scratch words `effect_origin_x/y`, `effect_frame`,
  `landing_flag`, `landing_depth`, `script_frame_flags`, `last_spawned_child` are written where the
  original writes them and read by nothing but the trace writer (game/state.hpp `Scratch`);
  `FollowerOverlapMode` is printed as 0 (tools/headless/ds_image.cpp). They go when the trace stops
  printing them. `shake_offset_bytes` is written and never read; `hud_dirty_count` could be a local
  of `update_hud`.
- **Duplicated:** the widescreen "each view cell" loop three times in present_tiles.cpp. `map_at` is
  defined twice (player_collision.cpp:40, objects_children.cpp:20).
- **Pickup 2Ch** is the axe and also `kLastBonusLetterRange` (pickups.hpp): the weapon test comes
  first, so the bonus-letter range really ends at 2Bh.
- **u16 holding -1:** `screens.intro[0].facing = 0xFFFF` (runtime/screens_frontend.cpp:126; the
  field is u16, left by batch 2).
- **Names the sprites settled** (docs/GLOSSARY.md): the exit item is a lighter (code: `key`); the
  end-of-level props are a pot (62h, code `kPropLid`) on a stove (64h, code `kPropPot`) with its
  flame; the gorilla's parts are its body, head, guarding arm and striking arm (code `kMiddlePart`,
  `kWeakPart`, `kGuardPart`, `kStrikePart`). To rename in the next batch that touches them.
- **Reconstruction errors found:** frontend.md:217 masks the script with 1Fh, the code uses 1FFFh;
  c/level.c:597 says the death bounce moves away from the view centre, it moves toward it.
- **The vertical scroll step** reads past its table for distances >= 132 (fine into coarse, coarse
  into JumpArcVelTable) and before it for negative ones (the pointer's own bytes, then frame
  hot-spot pairs). Only those two pointer bytes depend on the address 78C6h (batch 4).
- **Apply the glossary in code** (next naming pass): `vehicle` -> `glider`, `kAnimGlance` ->
  `kAnimIdleFidget`, `key` -> `lighter`, `kPropLid`/`kPropPot` -> pot/stove, `kMiddlePart`/`kWeakPart`/
  `kGuardPart`/`kStrikePart` -> body/head/guard arm/strike arm, tree parts A/B/C -> branches and
  foliage, the pickup types by their sprites (skull, grenade, bomb, light switch, water tap,
  utensils), the weapons club/hammer/axe/double axe.
- **Open: frame E5h.** The last hit of a breakable secret wall throws four particles of frame E5h
  (effects_cells.cpp:158; recon items-and-scoring.md 2 calls E5h "rock debris"), but sprite E5h is
  the word "EXTRA!". Either the wall really throws EXTRA! signs or the frame word means something
  else here; check with a picture of the scenario before naming `kWallPieceFrame`.
- **Effects/level findings:** the 32-bit score add is repeated in play_exit.cpp:85-87 (`add_score`);
  `tile_of`/`cell_at` exist in both effects_internal.hpp and level_internal.hpp (belong by the map
  dimensions); `enemy_transform_timer` is said to be read by its low byte but every read takes the
  word; the
  ROUTINE_MAP still names `terrain_directional`/`terrain_falling`, which no longer exist.
- **Creatures findings:** `kEntClimbing` (80h)
  also means "dies keeping its terrain response" for kinds that cannot climb. Scratch that is a
  local: `script_frame_flags`, `last_spawned_child`. Duplicates: `child_render_slot`/`owner_of`
  copied in effects_internal.hpp; the hit-burst frame word 2046h twice; the slope-height rule in
  player_collision.cpp and `child_slope_offset`. Modern-mode branches (inventory item 7):
  `is_in_camera_window`, `cull_far_creature`, the patroller's reach, `spawn_dropper`,
  `spawn_roller`, `spawn_debris_line`, the pool growth of the three allocators.
- **Flies, not fireflies** (59abec0): blues calls them flies (`fly_t`); the owner agreed. Blues
  removes the flies when the water tap is taken; the original only makes them flee for a while.
- **Copies left:** the PNG writer and crc32 in src/shell/png.cpp, tools/headless/png.hpp, three
  probes and tests/render/fade_test.cpp; `ScreenTextCell::ch` (scene_screens.hpp:86) should be
  `character`. The screens.cpp blitter copy is gone (batch 2a).
- **STATE_MAP shows the old types** of the fields batch 2b retyped (tools/state_map/gen_state_map.py
  119-194: PlayerFacing "1 or FFFFh", ShakeRows, PlatformDeltaX/Y, LastLandY, VScrollTargetRow,
  CheckpointX/Y, the boss block); regenerate. `PlayerSlot::vel_x_high()/vel_y_high()` are used only
  by that generator. Still u16 though they hold positions: `LevelHeader::level_start_x/y`, the
  generated `Level5Pose` x/y, `IntroSpriteBody::facing/hop_vel`, `GameOverItemBody::dy`,
  `iris_center_x/y`.
- **Still bare after the naming pass:** `returns_after_death` (play_level_state.cpp:53) repeats
  pickup types as numbers that `pickup::` names; effects_contacts.cpp:335 maps pickup type to weapon
  0..3 with literals (the `kWeapon*` constants are private to the player module); the behaviour
  corpus labels (`fly`, `key_items`, "wings taken") are recorded test data and keep their words.

