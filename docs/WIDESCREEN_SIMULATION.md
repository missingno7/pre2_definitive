# The true widescreen simulation

An optional, deliberate departure from the original game, off by default. With it the
simulation's own view is wider than 320 pixels: enemies wake, act and are culled across the whole
wide picture, the camera follows in the wider view, and the effect pools are larger. This is not a
presentation effect. It changes what the game does, so runs at different widths are different
games.

The classic simulation (320) is the default everywhere and stays bit-identical to the original,
including its pool capacities, search orders and overflow quirks. The variant is the same
simulation with its geometry read from a `ViewGeometry`, not a second implementation.

This is a port of pre2_recon's native widescreen variant (`docs/native-widescreen.md`,
`c/view.c`, `c/pools.c`, `native/level_regions.c` and the `pre2_view` / pool sites in `c/*.c`)
onto the typed simulation.

Where the simulations differ is decided in one place, `ViewState` (`game/view.hpp`). A rule reads
the active window `geo` (the original 320 x 176 window while the variant is off) or asks
`pools_grow()` (the pools below), `has_region()` (the region policy bounds the camera, the
activation and the world's right edge), `summaries_from_map()` (the tile summaries cover the view
read from the map) or `extra_width_px()`. Only `view.cpp` and `pools.cpp` read the variant flag.

## Turning it on

| Where | How |
|---|---|
| program setting | `simulation` = `classic` (default) or `widescreen`. In the settings on the page Game. |
| width | The widescreen presentation width of the chosen aspect (`mode` = `widescreen`), rounded down to a multiple of 16 and clamped to 320..640. With any other `mode` the game runs classic. |
| `Game` | `Game::Options::wide_simulation_width` (first level start), `Game::request_wide_simulation(width)` (later level starts), `Game::view_width()` (the width in effect). |
| headless | `pre2-headless ... --wide-sim WIDTH` (336..640 in steps of 16) |

The widths the aspects give (`window` follows the window shape):

| aspect | square pixels | CRT pixels |
|---|---|---|
| 16:9 | 352 | 416 |
| 16:10 | 320 (classic) | 384 |
| 21:9 | 464 | 560 |

## When the width applies

- The request is a run input, like a key. It is read only at LevelStart (`begin_level_view`,
  c/game.c LevelStart `pre2_view_begin_level`). The width never changes inside a level. A
  window or aspect change during a level changes only the presentation until the next level
  start or new game.
- Demos, attract mode, the front end, the exit, the tally, the game over and every screen use
  320. A demo never latches the variant (DemoPlayback), so demos replay as recorded.
- The exit sequence (c/level.c LevelTransitionStart) and the game over (GameOverPath) return to
  the authored 320 stage first (`view_stage`, c/view.c `pre2_view_stage`). Every render record
  from slot 2 on is freed, the camera is reframed around the player when the player stands past
  the 320 window, and the classic geometry is selected again.
- Level select, progress, passwords and the code screen are unaffected.

## Parameterised rules

Every rule below reads `GameState::view` (`game/view.hpp`). At 320 each one is the original
constant. Each site carries a comment that names its pre2_recon `c/` site.

| Rule (file) | Classic | Variant | Provenance |
|---|---|---|---|
| geometry (`view.cpp view_geometry`) | 20 x 11 tiles, follow 10 / 4..16 / 5..15, idle look 2 / 11h, entry pan 12 / 10 | `width/16` columns. Follow and idle-look thresholds are measured on the original 20-column window centred in the view. Entry pan is half the view. | c/view.c `aperture` |
| horizontal camera follow (`camera.cpp`) | constants | `geo.follow_*` | c/level.c UpdateHorizontalCamera |
| camera interval (`present_tiles.cpp` ScrollViewLeft / Right) | 0..CameraRightLimitCol | the region's `camera_min_col..camera_max_col` | c/render.c ScrollViewLeft / ScrollViewRight |
| vertical scroll limit (ScrollViewDown) | MapRows - 11 | the view's rows | c/render.c ScrollViewDown |
| tile row / column loads, summaries, redraws | 20x12 ring | the view's columns. The 20x12 ring keeps its own cells. The wide view is drawn from the map. | c/render.c DrawTileRow, RedrawOverlayTiles, AnimateTiles; c/player.c RedrawTileIfVisible; c/effects.c cell_change_apply |
| foreground over sprites | 20 columns | the view's columns | c/render.c DrawForegroundOverSprites |
| level entry pan (EnterLevelView) | threshold 12, 10 columns | half the view | c/level.c EnterLevelView |
| idle look-around (`player_states.cpp`) | 2 / 11h | `geo.idle_look_*` | c/player.c |
| player off-view test (`player_collision.cpp`) | 0Bh rows, 14h columns | the view's rows / columns | c/player.c UpdatePlayerCollision |
| player right limit (`player.cpp`) | camera limit + 20 columns | the region's world-right edge | c/player.c (`pre2_view.logical_right_px`) |
| death bounce limit (`play_level_state.cpp`) | camera + 160 | camera + half the view | c/level.c PlayDeathBounce |
| object activation window (`objects.cpp is_in_camera_window`) | [-2, 16h] x [-2, 0Dh] | [-2, cols+2] x [-2, rows+2], and inside the region's columns | c/objects.c IsInCameraWindow |
| child retire edge (`objects.cpp cull_child_at`) | 320 | the view's width | c/objects.c |
| patrol reach (`objects_children.cpp`) | 1E0h | 1E0h + (width - 320) | c/objects.c UpdatePatrolChild |
| drop-over-player spawn (`objects_spawn.cpp`) | dx 160+32, height 176 | half the width + 20h, the view's height | c/objects.c |
| approach spawner (`objects_spawn.cpp`) | 320 | the view's width | c/objects.c |
| effect source projection (`effects_pools.cpp` BuildEffectDrawList) | 20-record list | columns -2..cols+2, all 70 sources fit, the rest are freed | c/effects.c BuildEffectDrawList |
| terrain projection (`level_terrain.cpp`) | 160h x D0h, 7 records, terminator quirk | width+20h x height+20h, inside the region's columns + 20h, 16 records, no terminator quirk | c/level.c UpdateTerrainEntities; the 20h beyond the region is this port's |
| particle / fly plotting (`present_effects.cpp`) | 320 x 176 | the view's width and height | c/level.c UpdateEffectParticles, UpdateFireflies |
| sprite pass (`present_sprites.cpp`) | 140h-wide cull, original slot order | the view's width, descending role order with each role's extension records | c/sprites.c draw_object, DrawSpriteObjects |
| cave arrival (`level_triggers.cpp`) | the record's camera | the arrival region is selected first and its column is clamped into it. The row is clamped to the view. | c/level.c TryCaveTrigger, c/view.c `pre2_view_cave` |
| region refresh (`play_frame.cpp`, EnterLevelView) | none | the region's geometry at the current camera | c/game.c MainFrameStep, c/level.c EnterLevelView `pre2_view_refresh` |
| exit / game-over stage (`play_exit.cpp`, `play_level_state.cpp`) | none | `view_stage` | c/level.c LevelTransitionStart, GameOverPath |

## Region policy

`region_policy` (`game/view.cpp`) is a port of `pre2_region_policy` (native/level_regions.c).

- **Main region.** The requested width. The world's right edge stays at the header's
  CameraRightLimitCol + 20, so the camera maximum moves left by the extra columns.
- **Level 5 (the tower).** Columns 0..19 are the climbing room: 320, fixed. The lower encounter
  (camera 35..46, world right 66, entered through cave record 7E0F) keeps its moving 320
  aperture.
- **Level 9.** Columns 20..49 hold the panel graphics. The level is one fixed 20-column band at
  320 in every region, so no arrival can show the graphics bank.
- **Level 14.** One fixed 20-column vertical band at 320.
- **Locked cave rooms** (a nonzero follow gate). A stationary 320 screen at the arrival column,
  capped at ECh. The presenter centres it in the wide output.
- **Free-follow caves.** The requested width. The world reaches at least the arrival column + 20.
  The outer walls of these rooms are not mapped, so the wide view can show map cells beside them.
  The original's own idle look does the same at 320.
- **Secrets and map bounds.** Everything is limited to the 256 map columns and the map's rows.
  Columns outside the region are not candidates: nothing there is projected, woken or drawn as
  world.

Named deviation from recon's table: the main region's right camera is the level header's
CameraRightLimitCol, not recon's 124/140/140 for levels 1, 3 and 12. Recon's
native-widescreen.md says those values are not the shipped header values (108/236/236). 124 would
let the player reach columns the presentation blacks out (level 1 ends at column 128). 140 would
stop the player at column 160 of levels 3 and 12, whose worlds and exits reach column 256.

These rules are this port's own:

- **A locked room plays as the original does.** Recon's variant treats the edge of a locked
  room's screen as the edge of the world; in the original it is only the edge of the picture.
  Three consequences, each a defect that was found in play and fixed here
  (`tests/runtime/cave_edge_test.cpp`):
  - *Terrain projection.* The original projects a platform while it is less than 20h pixels
    outside the view, and the platform carries its rider for those pixels. That is what takes
    the player past the edge of a locked screen, where the out-of-view rule (more than 20
    columns from the camera) kills him. Recon keeps the projection strictly to the region's
    columns, so the platform stopped existing at the edge and the rider dropped off it inside
    the screen. The projection now covers the region's columns and the same 20h pixels beyond
    them (`view_terrain_candidate`).
  - *The player's right limit* is never left of the original's (the level's camera limit + 20
    columns). Recon's limit in a locked room is the screen's own right edge: an invisible wall
    where the original lets the player walk out and die.
  - *Checkpoint restart.* RestartFromCheckpoint clears the per-life follow gate, so the
    original's camera is free again and pans to the checkpoint. Recon keeps the cave's region:
    its camera interval (the locked screen's one column) then holds the camera away from the
    checkpoint, the player is out of view on the first frame, and every restart costs a life
    until the game is over. The region is now chosen again at the restart (`view_checkpoint`):
    the main region, or in the tower level the lower encounter when the checkpoint lies in its
    columns.

- **Exit / game-over stage clamp.** `view_stage` clamps the reframed 320 camera to the region's
  last 320 column (world right - 20). A player at the world's right edge then does not pull
  columns past the world into the exit picture. The resulting stage equals the classic one.
- **Frozen picture.** When the composing image is reframed to the 320 window, sprites wholly
  outside it leave the Scene record (`reframe_composing_image`). A 320 picture never holds an
  invisible sprite. Dots keep their place in the draw order.

Unresolved (as in recon): after a return trip through a cave record the region is that record's
cave region, not Main (a checkpoint restart and a level start choose it again). The extents of the 36 free-follow cave rooms are not proven.

## Pools

`game/pools.hpp` is a port of c/pools.c. In the variant each growable role starts at its initial
capacity. A full pool doubles once per allocation, up to the maximum. At the maximum the
allocation fails like the original's full pool, with none of the original's overflow quirks:

- An exhausted pop-up pool leaves LastDebrisSlot unset.
- SpawnDebrisLine leaves the rest of its line absent.
- There is no AllocDebrisRecord overrun.

| Role | Original | Variant initial | Variant maximum | Extension slots |
|---|---|---|---|---|
| children | 12 | 24 | 128 | 116..231 |
| burst particles | 32 | 64 | 256 | 232..455 |
| source projections (effect draw list) | 20 | 70 | 70 | 456..505 |
| debris sprites (pop-ups) | 16 | 32 | 128 | 506..617 |
| point effects (rope dots) | 20 | 40 | 256 | (points, no slot) |
| terrain projections | 7 | 16 | 16 | 618..626 |

- The original records keep their slots and order. The extension records follow them in role
  order, so a record's render slot number (and the Scene sprite id `(gen << 11) | slot`) stays its
  identity.
- The classic simulation never touches the extensions.
- The capacities return to their initial values at every ResetRenderSlots.
- The Scene limits cover the maxima: `kMaxSceneSprites`, and `kMaxSceneDots` = 255 x 3 flakes +
  256 points + 20 flies.

## Publication

The wide gameplay Scene keeps the original draw order and stable ids. Its `view_width` is the
effective width: 320 inside a fixed region.

- The presenter renders at that width and centres a narrower picture in the output.
- The flake field stays the original 320-wide screen-space field, tiled across a wider view.
- Screens, the tally and the exit keep the 320 layout.
- The margin capture (`record_margin_sources`, docs/WIDESCREEN.md) runs in the variant too,
  relative to the variant's own window (`view_width` x 176), through the pool role accessors.
  A picture wider or taller than that window (a width that is not a multiple of 16, no HUD) shows
  the world beside and below it.
- Map columns beyond the backdrop's 320 columns use the `backdrop` setting (black / mirror /
  stretch, or the seamless repeat of the levels whose backdrop tiles).

## Verification

`tests/runtime/wide_sim_test.cpp` (CTest, with game data):

| Test | What |
|---|---|
| `wide_sim_480`, `wide_sim_640` | 16 levels x Beginner + Expert, 3000 ticks of scripted input (right, jump, fire). Each run is done twice and the hashes must match. Checked every tick: latch, camera inside the region, view inside the world, player inside the world, pool use within capacity. Checked every picture: no duplicate sprite id, every sprite inside the view. Beginner mode ends before levels 8 and 9 (the CASTLE picture). Those two runs check that no wide picture appears. |
| `wide_pools` | Growth steps (24, 48, 96, 128 children; 64, 128, 256 bursts). Children, bursts, pop-ups and points are each driven to exhaustion: failure is clean, LastDebrisSlot stays unset, SpawnDebrisLine runs on an empty pool, the fixed roles do not grow, the render order is a bijection, and the per-frame passes and the sprite pass run with every pool full (no duplicate id). The classic counterpart keeps 12/32/16/20 and 116 slots. |
| `wide_geometry` | Classic geometry equals the original constants. 640 geometry. The attract demo at a 640 request plays at 320. Camera edges of every level's main region. All 44 cave arrivals land inside their region's interval with the destination on screen. All 15 exit sources are candidates and reachable. |
| `wide_cave_edge` (`cave_edge_test.cpp`) | The eight locked rooms. The platform ride out of a room's right edge ends in the same death as in the classic simulation (tick, player X, camera); the restart returns to the main region and costs no further life. Random play inside every room equals the classic simulation tick for tick (player, camera, lives, energy, score, random seed). |
| `wide_regions` | Level 5 tower room and lower band. Levels 9 and 14 are one 20-column band (columns from 20 on are not world). Locked rooms: 320 at the arrival column, capped at ECh. Real arrivals: respawn on a cave source tile and crouch. |
| `wide_progression_480`, `_640` | Level finish leads to the next level for all 16 levels, and the next level runs the variant. Death, respawn, game over and the front end. Boss arenas of levels 2 and 8, the level-2 defeat, the level-5 tower sequence, level 9's script, the warp to 0Eh, and the ending into the front end. |

The classic oracle (`tools/headless/run_all.py`, quick, `--full --frames`, `--pictures`) is
unchanged and passes. It runs only the classic simulation.

## Known rough edges

- The boss gauge (frame 309) is anchored to the simulation's screen origin. When the
  simulation is classic and the display is wide, it follows the original aperture.
- Scene dots (particles, flies, flakes) carry no ids, as in the classic Scene.
- The flake field is tiled with period 320 across a wide view.
