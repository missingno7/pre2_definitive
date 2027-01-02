# Open questions

The reconstruction references below are under `docs/specification` in the reference checkout.
The game uses the GOG program as its reference. [Observable deviations](DEVIATIONS.md)

## Compatibility cases

| Class and code | Original rule and why it stays | Reach, coverage and open question |
|---|---|---|
| Kept fault and technical limit. `player_anim.cpp`, `player_collision.cpp`, `original_layout.cpp` | The animation cursor and ceiling-push pointer alias the first data word when unset. Down+Left on level 0's first tick gives frame word B651h and advances the cursor to 2 in both traces. Later reads can walk from the font into live state. | Cell 7565h starts with side class 0 and no dip bit in all 16 GOG levels. It lies in the authored map or decoded backdrop and outside every secret and rising-block write. The ceiling push therefore leaves the first word alone in these levels. Keep the bounded alias for changed levels. The original's animation walk after the first word remains incomplete. See `player.md` and `physics-and-collision.md`. |
| Kept fault. `player_weapons.cpp` | The release tail uses a row offset with the previous routine's record base. A successful throw reads the new projectile's Y or frame. Other airborne releases read the player or dust records. The next throw starts from the saved overlay position. | Reachable on releases and on a full projectile pool. Full state traces and `behaviour_controls` check attacks. Removing these reads needs a proof that every later launch overwrites the hidden position first. See `player.md`, `UpdatePlayerStateAttack`. |
| Kept fault and technical limit. `boss_level5.cpp`, `frame_metrics_as_read` | A hit at branch pose zero wraps to an entry beyond the pose table. The two observed entries place the branch beyond the map. Any signed-byte hot spot still leaves it beyond the widest view, so the sprite pass can cull it without reading the stray metrics. Flipping the flash bit of a free mirror creates a separate frame beyond the sheet. | The tree routes and full frame traces check the modelled state. The original can source pixels from neighbouring memory. The C++ version lacks pictures for those out-of-sheet frames. The wrapped branches cannot enter the view; the missing pixels concern the separate free-slot flash. See `bosses.md` §3. |
| Kept fault and technical limit. `vertical_scroll_step_as_read`, `scroll_view_up` | The band can ask for a negative distance. DOS reads the hot spots and nearby bytes as steps. The camera carries at most one tile row and may leave an out-of-page fine offset. | `boss08` reaches FineScroll F8h at 0:848 and has 52 ticks with FineScroll at least 16. The existing frame cutoff remains at 0:847 and state is checked to the end. Far positive indices still need a route or bound. See `camera.md` §3.5 and §4.3. |
| Kept fault and technical limit. `fill_map_memory`, `overlay_backdrop` | Packed cells can wrap above row zero or read below the authored map. Decoded level and backdrop bytes occupy that same address space. The native map zeros the rest. DOS can leave compressed data or music there. | Food and creatures can encounter accidental terrain above the map. The generated differential has the existing adjustment for that residue. No general rule for other machine configurations has been found. See `level-format.md` and [Cells above the map](DEVIATIONS.md#cells-above-the-map). |
| Kept fault. `trap_fill_row`, `build_level_tiles` | Reset restores a stale fill cursor. The vacated rows get the bank header and heap residue. A missing tile graphic then uses a slice of the existing sprite sheet. | Both trap levels can show it and change collision. `game_rising_block`, the trap corpus, the differential and `gen_tables.py --check` cover it. DOS host residue outside the reference configuration remains unknown. See `proximity-trap-residue.md` §7. |
| Kept fault. `spawn_score_popup`, `kill_creature`, `tick_score_popups` | A full classic pool leaves the previous popup index and can shorten that popup again. Some pickups wait for a popup slot to free. A countdown written below zero wraps. | Full pools are reachable. `wide_pools`, `runtime_pickup_popups` and the item and enemy corpus exercise exhaustion and collection. The exact original popup carryover across unusual combinations of kills has partial route coverage. See `entities.md` §9–10. |
| Kept fault and technical limit. `audio/core/quirks.cpp`, `audio/core/mixer.cpp`, `runtime/game.cpp` | An inclusive sample end can read the next byte. A loop can write into another voice's fields. An order can reach past the order table. The first bytes left by the loader can change the PCM on reload. | Shipped tracks reach these cases. `audio_faithful_quirks` and `audio_parity` check state and PCM, including supplied tails. The game uses each song's first reference tail. Predicting later tails needs the previous loads and the reference decoder's writes. See `audio.md` and [the sound notes](../src/audio/README.md). |
| Technical limit. `screens_credits.cpp`, `load_level`, `screens_gameover.cpp` | The DOS load segment changes two font bytes. A stale segment can fill unused slot bodies, and game over reuses bodies with old fields. The port uses the reference glyph bytes and keeps the unused fields bounded. | The late-year page and game-over routes are visible. `fe_late_year`, `gameover` and `giveup` cover them. Other load addresses and interrupt histories can give other unused bytes. See `unresolved.md` M6 and [verification](VERIFICATION.md). |

## Bounds still worth checking

| Class and code | Original behaviour and current evidence |
|---|---|
| Unproved hypothesis. `alloc_rope_dot`, `try_cave_trigger_finish` | The seventh emission before the dot pass overruns the 20 DOS records. A cave arrival runs the objects again before clearing the first batch. On a 640-pixel expert forest route, four anchors emit eight lines at the cave from cell (51, 21), arriving at (48, 112) px. The classic runs reached six lines. A classic overflow route remains open. See `c/level.c` `TryCaveTrigger`, `entities.md` §10 and `wide_pools`. |
| Technical limit. `update_platforms` | DOS with seven projected platforms underflows the clearing loop. The checked motion ranges of all GOG platforms give an upper bound of six in any view, including the 640-pixel variant. A custom placement can still reach the classic stop. See the table below and `entities.md` §11. |
| Unproved hypothesis. `frame_metrics_as_read`, `frame_height_as_read`, `player_anim.cpp` | The bounded windows cover observed adjacent-table reads. The other reads land in unrelated data. Prove a bound for frame changes after a ceiling push. The null charge cases, `game_sprite_pass`, `game_hitbox` and the secret and cave routes exercise the current rules. |
| Technical limit. `boss.cpp`, `boss_pose.cpp`, `boss_level5.cpp`, `boss_level9.cpp` | The original's bad script entries and missing joints read or scan other data. Pose manifests cover all authored gorilla ops and the authored scripts are checked by the generator. The part-slot readers follow initial placement. Leap reach is bounded by the shipped boss factor. The remaining coverage gap is a route through every tree counter edge and minotaur repeat. |
| Technical limit. `objects.cpp`, `objects_children.cpp`, `objects_spawn.cpp`, `player_anim.cpp`, `player_weapons.cpp`, `original_layout.cpp`, `wind.cpp` | Script or dispatch escapes would run other instructions or read neighbouring data. Decoded kinds and the authored jump, weapon and wind tables bound the ordinary paths. The two launch rises and all four release variants have fixed callers. The wind never exceeds 255 flakes. The generator and enemy, controls, flight and wind corpus cover these rules. Unusual script entry points from modified data are outside that evidence. |
| Technical limit. `effects_cells.cpp`, `effects_contacts.cpp`, `effects_hits.cpp`, `effects_pools.cpp`, `level_rewards.cpp`, `play_exit.cpp` | Only real weapon slots call the secret hit path. Eleven counted bounces and two stomps bound the kill-popup tier. Tally underflow and out-of-table classes require item kinds absent from the reference data. The wide draw list holds every pickup. The original deliberately crashes above 99 lives and divides by 25,000 into a word. The corpus checks the lives cap and scoring. Cumulative score above the divide limit has no proved play bound. |
| Technical limit. `level_triggers.cpp` | An altered fill cursor can read other memory. An invalid cave target can hang the pan. The trap and cave routes exercise the supported cases. A new level or changed region could violate those bounds. |
| Technical limit. `present_*.cpp`, `present_internal.hpp`, `sound.cpp`, `player.cpp`, `player_states.cpp` | Scene capacities bound the possible sprites, ropes, flakes, foreground cells and HUD elements. Original drawing had no corresponding lists. Authored music slots and pitch and dust-ring writers define the other limits. The pool, fade, margin, audio and scene tests check known maxima. New scene producers must keep the capacity proofs in `scene.hpp` valid. |
| Technical limit. `runtime/game.cpp`, `play_program.cpp`, `play_level_state.cpp` | Level, demo and flow guards reject bad inputs before indexing or resuming a nonexistent phase. The original's warp return can scan beyond its table. Shipped second parts leave by exits and the first-match return lookup now stays within the route table. `runtime_startup`, `game_tables_agree` and the leave and carry routes check these cases. |

## Rope and platform bounds

The rope columns count all rope spawners and then the maximum in one spawn window, in beginner/expert order. The windows are 25 or 45 columns by 16 rows, with inclusive edges. Spawners from earlier windows can still have live children. Between dot passes there are at most two object updates, including a cave arrival. Even if both updates emit for every expert spawner in the largest level, that is 120 dots, below the wide pool's 256.

Platform bounds count rectangles that can intersect a projected view after expanding it by 31 pixels on each side. Each moving platform's full speed and reversal cycle returns to its starting position. A rider can release a pause at zero speed. A falling platform keeps its X and stays above the bottom-map limit plus its last step. The rectangles ignore which platforms can be ridden together, so this is an upper bound across all camera positions.

| Level | Rope total B/E | One 320 window B/E | One 640 window B/E | Platforms total | Upper bound 320/640 |
|---|---:|---:|---:|---:|---:|
| 00 | 4/4 | 2/2 | 2/2 | 3 | 2/2 |
| 01 | 10/20 | 3/6 | 3/6 | 9 | 4/5 |
| 02 | 3/4 | 3/3 | 3/3 | 5 | 2/4 |
| 03 | 0/0 | 0/0 | 0/0 | 7 | 2/3 |
| 04 | 15/16 | 4/4 | 5/5 | 1 | 1/1 |
| 05 | 3/5 | 3/3 | 3/3 | 2 | 2/2 |
| 06 | 9/11 | 3/4 | 3/4 | 14 | 5/5 |
| 07 | 9/10 | 3/3 | 5/5 | 4 | 2/2 |
| 08 | 16/16 | 3/3 | 5/5 | 13 | 6/6 |
| 09 | 0/0 | 0/0 | 0/0 | 0 | 0/0 |
| 0A | 0/0 | 0/0 | 0/0 | 0 | 0/0 |
| 0B | 0/0 | 0/0 | 0/0 | 0 | 0/0 |
| 0C | 0/0 | 0/0 | 0/0 | 0 | 0/0 |
| 0D | 0/0 | 0/0 | 0/0 | 0 | 0/0 |
| 0E | 0/0 | 0/0 | 0/0 | 1 | 1/1 |
| 0F | 0/0 | 0/0 | 0/0 | 1 | 1/1 |

## Engine candidate

`tile_plane_byte` and `decode_picture_into_map_memory` in `game/level_load.cpp` pack indexed pixels into plane-major bytes. The engine already provides the reverse operation. A matching `void def::pack_planes_into(ByteView pixels, int width, int height, int planes, int stride, std::span<std::uint8_t> output)` could own the bit packing for a second user. The game would still decide where to copy the packed bytes and discard any part past its map buffer.
