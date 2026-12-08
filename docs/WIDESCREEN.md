# Faithful widescreen margins

The faithful widescreen presentation shows the original 320x176 play window unchanged. Around
it, the presenter draws world content that the original keeps outside that window. This file
lists which objects are shown in the margins and how, what is never shown, and how this is
checked.

## Rules

- **The simulation does not change.** The margin capture (`record_margin_sources`,
  `src/game/present_sprites.cpp`) runs at the end of DrawSpriteObjects. It reads `GameState`
  through a const reference and writes only the composing image's sprite list. Nothing in the
  simulation reads that list back. It writes no game state, uses no gameplay RNG and steps no
  timers. Margin dots (`record_margin_dot`, `present_effects.cpp`) follow the same rule.
- **The 320 picture is bit-exact.** Margin sprites have `margin_only` set. The renderer draws
  them in a rear pass and only outside the simulation's window (320x176 classic), so every pixel
  of that window is the faithful picture (the F and V lines of the oracle). Margin sprites trail
  the sprite list as one run, after the regular sprites, in the pass's slot order. With the
  follow camera (`docs/CAMERA.md`) the picture has no fixed simulation window, and margin
  sprites are drawn whole.
- **A margin object is drawn where, and in the pose that, the simulation will use.** When the
  camera reaches it, the regular sprite takes over at the same position and frame.
  - Interpolation matches sprites by `SceneSprite::object` (the
    authored record: effect source, terrain entity or entity record) as well as by id.
  - An entity key matches only from a margin record. A dead child therefore never glides to
    its respawn point.
- **Gone objects are never shown.** This covers a collected effect source (frame FFFFh), a
  retired entity (sprite FFFFh), an entity with a live child (busy flag 4; the child itself is
  shown), and an expert-only entity outside expert mode.
- **No duplicates.** Each object is published once:
  - A record in a render slot is shown only as that slot.
  - A source in the draw list is shown only as its draw-list slot.
  - A projected terrain entity is shown only as its terrain slot.
  - A busy entity is shown only as its child.
- **Regions still apply.** The presenter blacks everything outside the level region, so
  margins do not reveal unrelated rooms or graphics storage. This covers the locked 320
  aperture of caves, the level 5 tower, level 9 (and its panel columns), level 0Eh, and the
  bottom of level 0Dh. A margin sprite outside the region is not visible.
- **The margins reach beside, above and below the window.** The capture covers the window grown
  by `kMarginReach` (1728 px) to the left and right and `kMarginReachY` (176 px) up and down
  (`src/game/scene.hpp`), so that a presentation camera of its own (a dead-zone camera that
  leaves the simulation's window) never sees an object vanish at the top or bottom of its
  picture.
- **The widescreen simulation has margins too.** With `s.view.variant` the capture runs relative
  to the variant's own window (`view_width` x 176). It walks the render roles through
  `src/game/pools.hpp` (`render_count` / `render_slot`, `draw_list_at`, `terrain_at`,
  `pool_count`), extension records included, so both simulations share one implementation. The
  faithful renderer's window exclusions use the scene's `view_width` x `view_height`.
- **Mode switch.** `GameConfig::margin_sources` has three values:
  - `All` is the default.
  - `SleepingTerrain` is the reconstruction's allowlist (`native/enh_margin.c`). It shows only
    directional terrain entities at rest that no terrain slot draws, inside the window's rows.
  - `None` turns the capture off.

## Coverage fields

`GameplayScene` says how far its lists can be trusted:

- `reach_x`, `reach_y`: the lists are complete within this distance of the window. They are
  `kMarginReach`, `kMarginReachY` on a World image whose capture ran completely (`All`). They are
  0, 0 otherwise: with `None` or `SleepingTerrain`, on Cleared images, on the frozen iris image
  (its lists are not renewed by the iris passes), and on an image reframed to the 320 stage by
  `view_stage` (its margin sprites and points are removed).
- `subject` (`CameraSubject`): the player's record as the pass draws it (`present`, `x`, `y`),
  `grounded` (AirborneFlag 2 after UpdatePlayerCollision: on ground or riding a platform),
  `flying` (alt mode), `held` (death bounce, exit, game over, or RespawnState / EndSignal /
  LevelEndMode set) and `look` (the idle look-around asked for a pan to the left / right in this tick).
- `camera_band_row`: the lowest row the simulation's camera can rest at with the player where he
  is (CameraBandTopRow + 1 while the band holds the view up, else `camera_limit_row`).
- `SceneSprite::attached`: slot 0, the player's overlay, moves with the player.

Classes the capture does not represent are not covered by the reach: entity kinds 0, 10, 11 and
12 before their spawn, and the snow flakes (a screen-space field).

## Classification

| Class | State outside the window | Shown | How |
|---|---|---|---|
| Effect source (DATA 8F1Dh, 70 records) not in the draw list | frozen; BuildEffectDrawList takes it into a slot when its column is in cam..cam+16h | yes | its frame word at its current X/Y, which is where the draw list resumes it. Flash bit shown as a flash |
| Effect source in a draw-list slot (55..74), culled by the window | live, sway stepped | yes | live slot (its own id, frame, mirror) |
| Collected effect source (frame FFFFh) | gone | no | - |
| Terrain entity, directional or falling (16 records), not projected | moves every tick regardless of the camera | yes | current X, Y-2 (the unridden projection), its frame |
| Terrain entity in a terrain slot (91..97), culled by the window | live | yes | live slot |
| Entity kinds 1..9 (spawn a child when in the camera window), no child | waiting for the camera | yes | its frame word at its point: the pose and place of the child's first frame |
| Entity with a child (busy) | the child is live | child only | live slot 11..22 |
| Entity retired (sprite FFFFh) | gone | no | - |
| Entity expert-only (kind bit 7) outside expert mode | never spawns | no | - |
| Entity kinds 0 and 10 (player-relative tile boxes) | spawn at the player | no | they have no position of their own |
| Entity kind 11 (random Y) | spawn point is random | no | it would need the gameplay RNG (NextWindRandom), and its first state is hidden |
| Entity kind 12 (launched on approach) | spawned by the player's distance, not by the camera | no | the original shows nothing before the spawn, inside its window too |
| Children, projectiles, trail, particles, pop-ups (render slots 0..90), culled by any window test (X or Y) | live | yes | live slot. Blink shown, pending flash (4000h) shown as a normal draw (the original flashes it at the first draw inside the window) |
| Boss parts, level 5 mirrors (98..107) | live | only inside regions | live slot. Level 5 and level 9 are 320-wide regions, so their margins are black |
| Gauge frames (108..) and frames outside the frame tables | - | no | not world sprites |
| Inactive boss (before its fight) | not drawn by the original | no | it has no record to draw |
| Chain-dot particles, fireflies | live | yes | margin dots, within the reach on every side |
| Snow flakes | screen-space | no extension | they are a screen effect, not world content |
| Tiles: map, animated tiles, foreground, cell changes, secrets | the map is the state | yes (already before) | map with anim phase and foreground regeneration. Secret walls stay camouflaged as the map shows them |
| Cave and locked-room content | another region | no | region aperture |

## Measurement

`pre2-margin-probe` (`tools/margin_probe`, ctest `margin_probe_all_levels`) plays a scripted
run of every level for 44 s: right with jumps and fire, then back left, then right again. When
the player makes no progress it holds Down. Lives are kept at 9. Levels 8 and 9 and the levels
with expert-only entities also run in expert mode.

Each run is presented at widths 356, 468 and 640, once with `SleepingTerrain` (before) and once
with `All` (after). The probe counts the following:

- **pop-in**: a sprite of an object that already existed in the previous view and appears
  entering from the side, within the play rows, with no sprite for it in the previous view.
- **spawned**: a new allocation that first appears in the margin. This is a spawn, not a
  pop-in.
- **duplicates**: two sprites of the same object in one view.
- **handoff**: a margin record replaced by the object's regular sprite.
  - It is **discontinuous** if the frame or mirror changes, or if the position steps by more
    than max(3, the object's own step).
- **forbidden**: a margin sprite anchored outside the level region.
- **reappeared**: a margin sprite of a source or entity that was collected or retired earlier.
- **excluded**: an expert-only entity in a beginner run.

Result (468 columns shown; 356 and 640 in the totals):

| Level | Pop-in before -> after at 468 |
|---|---|
| 00h beginner / expert | 2 -> 0 / 7 -> 0 |
| 01h beginner / expert | 17 -> 0 / 21 -> 0 |
| 02h beginner / expert | 17 -> 0 / 22 -> 0 |
| 03h | 15 -> 0 |
| 04h | 9 -> 0 |
| 07h | 1 -> 0 |
| 0Ah | 8 -> 0 |
| 0Bh | 7 -> 0 |
| 0Ch | 6 -> 0 |
| 0Dh | 16 -> 0 |
| 05h, 09h, 0Eh (320 regions), 06h, 08h, 0Fh | 0 -> 0 |

Totals for 356/468/640:

- Pop-in: 87/158/158 before, 0/0/0 after.
- Duplicates: 0/0/0.
- Handoffs: 0/0/0 discontinuous, of 198/201/201. The largest handoff step is 6 px.
- Forbidden: 0. Reappeared: 0. Excluded: 0.

Limits of the run:

- On level 06h the scripted player stays near the start.
- On level 0Fh it shows no margin sprites.
- No run reaches a locked room.

## State independence

The ctest `headless_margin_state_independent` runs 21 oracle scenarios (level00..0F, respawn,
checkpoint, expert_new, warp_bonus, boss02) with `--margin-sources none`, `terrain` and `all`.
It uses `--trace-level full --frames --pcm-hash` and requires byte-identical traces: state,
faithful pictures and audio.

## The world map and the mode and code screens

These three screens are also drawn as wide as the picture (`render/screens.hpp`
`render_ring_wide`); the original's 312 columns are shown exactly as the original shows them.

- World map: the original scrolls the map in from the right, so its window's right edge is the
  column being revealed. The wide picture keeps that edge at its own right edge and shows more of
  MAP.SQZ to the left, with the stage marker stamped where the original stamps it.
- MODE and ENTER CODE: the original scrolls the MOTIF picture and feeds what leaves the window
  on one side back in on the other, so the background is MOTIF.SQZ repeated every 320 columns and
  every 199 rows. The scene publishes the phase of that pattern (`RingView::motif_x`,
  `motif_y`) and the wide picture continues it on both sides of the window. The original's own
  display memory beyond its window is not used: it holds stale bytes there. Inside the window the
  original's last row is one scroll step stale, and is shown so.
- With smooth transitions the scroll of all three is drawn between the original's steps.

`tests/render/wide_screens_test.cpp` checks, at three widths, that the window equals the
original picture, that the MODE window is the MOTIF pattern the margins continue (all rows but
the last), and that consecutive world-map pictures are translations of each other.
