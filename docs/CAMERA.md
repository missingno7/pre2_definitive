# The modern camera (setting `modern_camera`)

The original moves its camera in whole tiles: it parks while the player crosses most of the
screen, then pans 16 pixels a frame until he is near the other side. Vertically it scrolls when the
feet leave rows 3 to 9 of 11 and runs until they reach a target row. That camera is part of the
game: what is active, what is drawn, where a thrown weapon ends and where the player dies depend
on it. It is the default and stays exactly as it is.

`modern_camera` replaces it with a dead-zone camera made for this game's movement. It is **the
simulation's camera**, not a second camera for the picture: there is one camera position, and the
rules of the game that depend on the camera use it.

| | Original camera (default) | Modern camera |
|---|---|---|
| Camera position | tile column, tile row + FineScroll | the same state, plus a fine X of 0..15 pixels |
| Who moves it | UpdateHorizontalCamera, UpdateVerticalCamera | the follow controller (`src/game/follow_camera.*`) |
| Enemies wake, sprites are culled, weapons end, spawners work | at the camera's window | at the camera's window, which is the picture |
| Demo recordings, oracle traces | exact | not kept: the camera is an input of the game, so play differs |

A modern camera for the picture alone (the earlier `smooth_camera`) left the game's rules at the
window of a camera nobody saw: an enemy stood still inside the picture until the hidden window
reached it, and a thrown weapon ended at an invisible line. That camera is gone.

## One camera

- The mode is a run input like the widescreen simulation (`Game::request_modern_camera`). The
  simulation takes it over at the head of a gameplay tick, so the setting works at once; the
  change is a camera cut (turning it off puts the camera back on its tile).
- The setting is offered in every display mode, the faithful one included: it is an option of the
  game, not of the picture.
- **A demo always plays with the original camera.** It is a recording of the original game.
- The camera's position is the simulation's own: `CameraCol`, `CameraRow`, `FineScroll`, and
  `fine_x` (0 with the original camera). Nothing else holds a camera position. The scene
  publishes `camera_x = CameraCol * 16 + fine_x`; the presenter interpolates between two ticks'
  cameras exactly as it does for the original camera and has no camera of its own.
- The controller moves the camera only through the original's scroll routines (ScrollViewLeft /
  Right one tile at a time, ScrollViewUp / Down by pixels), so every limit they apply holds
  unchanged.
- Rules that work in pixels (the sprite pass's culls and its "drawn" flag, points, the iris
  centre, the death bounce's side) use the pixel camera. Rules that work in tiles (object
  activation two tiles around the window, the effect draw list, animated tiles, the out-of-view
  death) keep the tile camera; their margins cover the fine X.

## What follows from it

| Rule of the simulation | With the modern camera |
|---|---|
| Enemies of the "spawn when visible" kinds wake two tiles outside the window. | They wake just outside the picture. |
| A thrown weapon that the sprite pass did not draw is freed in the next tick. | It ends at the edge of the picture. |
| Spawners that work from the window's edge. | Their objects enter from the edge of the picture. |
| A child that was not drawn and is far from the player is put back or retired. | The same rule, measured from what the picture shows. |
| The player dies more than 20 columns or 11 rows from the camera. | Unchanged; the camera follows him. |

This holds at 320 pixels and in the widescreen simulation (`docs/WIDESCREEN_SIMULATION.md`),
whose window is as wide as the picture. A wide picture of the classic 320 simulation
(`docs/WIDESCREEN.md`) shows margins beside the simulation's window with either camera; there the
rules still apply at the 320 window in the middle, so for a wide picture choose the widescreen
simulation.

## Authored restrictions

| Restriction | How it is kept |
|---|---|
| Locked cave rooms, boss arenas (ScrollFollowGate) | no camera update at all, as in the original; the record's camera, fine X 0. When the gate opens the controller closes the gap to the player in a glide |
| Levels without horizontal follow (level flag 2) | X is not touched |
| Forced vertical scroll (level flag 4, the tower) | Y is the original's routine |
| Left and right limits, the conditional right limit (CameraRightLimitCol / ECh), map bottom | applied by the scroll routines the controller moves through |
| Camera band (CameraBandTopRow: levels 5, 8, 0Dh) | the controller's lower bound while the player is above the band's line (CameraBandTopRow + 1, the lowest row the original camera rests at). A camera below it when the rule begins to hold is pulled up at 6 pixels a tick |
| The tower level's lower encounter (columns 35 to 65) | own rule: while the player is in its columns the camera's first column is 35. The original camera never shows the tower beside the walled encounter because it only moves near an edge of its window; a camera that keeps the player near the middle would |
| Regions of the widescreen simulation | the scroll routines' region interval |
| Exit, tally and game-over stages | the modern camera ends when the stage is selected |

A level start, a respawn at a checkpoint and a cave arrival in a room that follows place the
camera at once (the player in the middle of the zone and of the ground band, then the limits)
before the picture is revealed. The original's entry pan is not run.

## Behaviour

All values are in `src/game/follow_camera.hpp` (pixels at the original scale).

**Horizontal.** A dead zone of 20 % of the view's width, at least 64 pixels (the 320 view) and at
most 128.

| View width | 320 | 356 | 468 | 640 |
|---|---|---|---|---|
| Zone | 64 | 72 | 94 | 128 |

While the player's X is inside the zone the camera rests. When he crosses an edge the camera
moves by the excess, so he stays on that edge. When he stops, the camera stops in the same tick.
After a turn he walks across the zone before the camera moves the other way. There is no
recentring and nothing that could overshoot.

**Look-ahead.** The zone is not fixed to the middle. While the player pushes the camera on a zone
edge, the zone shifts against his direction by half of what he moves, up to one zone width from
the centre. A running player therefore ends on a zone edge at 40 % of the view with 60 % of the
picture ahead of him (192 of 320 pixels; the original camera shows about 230, the centred zone
showed 128). The shift changes only in ticks in which he pushes the camera: it does not move
while he stands, it does not follow the direction he faces, and a turn inside the zone moves
nothing. After a turn he crosses the zone, then the camera swings over at one and a half times
his speed until the other side is reached.

**Vertical.** The camera frames the body, a fixed 16 pixels above the feet (not the sprite's
current cel). The rows below are body rows of the 176-row play field.

| State | Band (rows) | Why |
|---|---|---|
| standing, walking, riding a platform | 88..120 | steps, slopes and rides move the picture only once the body leaves the band; on its edge the camera follows exactly, so the player stands still in the picture during a ride |
| jumping, falling | 20..120 | the top is the highest jump (64 pixels) above the ground band's top: no jump from a resting place moves the picture |
| a fall deeper than 24 pixels below where the player left the ground | the bottom rises from 120 to 72 over the next 96 pixels of depth, at most 4 pixels a tick faster than the player | the picture shows where he is falling to |
| flying (the hang-glider) | 72..104 | the same room above and below |

When the body is outside its band and its own motion does not close the gap (a landing on a
higher ledge, the end of a long fall, a limit that let go), the rest is closed in one glide of
whole pixels: up to 6 a tick, starting gently and braking evenly onto the band's edge.

**The idle look-around** of the original (keypad 5, or left and right together, while standing)
asks the controller for a pan: 16 pixels a tick in the direction faced until the player is 40
pixels from the opposite edge, and back when it ends.

**While the player is not under control** (the death bounce, the level exit) the camera holds
still.

## The picture

The presenter shows the simulation's camera. Between two ticks the camera and every moving sprite
are interpolated with one fraction (a multiple of 1/65536) and every world position becomes a
screen position once: `floor(world - camera + 0.5)`. Tiles, points and the foreground are drawn
from the raster camera `ceil(camera - 0.5)`, for which that rounding is exactly
`world - raster camera`, so a sprite that does not move stays on its tiles. Because a dragged
camera moves by exactly the player's displacement of the tick, the interpolated player stands
still in the picture to the pixel while the world scrolls, at any refresh rate.

`modern_camera` implies `interpolate`.

## Developer overlay

`--camera-debug` draws the camera's state over the gameplay picture: the horizontal zone with its
shift, the bands and the fall line, the body anchor, the simulation's window and the region, and a
box for every sprite (drawn by the simulation's pass, or a margin sprite).
It uses the active pack density and works in the faithful and smoothed views.
The overlay is limited to gameplay world pictures, where the camera and its bounds apply.

## Foreground tiles

Independent of the camera. The original draws foreground tiles over the sprites only around each
drawn sprite and only into the first 160 rows of its page, and the scene carries that list. With
`interpolate` (which the modern camera implies) the renderer used to replay the list in pictures
in which no sprite had moved and to draw the neighbourhoods from the map in pictures in which one
had. The two do not cover the same tiles, so the foreground over a sprite flickered, for example
while objects moved on alternate ticks.

With interpolation every picture now uses one rule: the neighbourhood of every listed sprite at
its presented place, from the map, with no row limit. Without interpolation the picture is the
original's, with the original's list.

Drawing every foreground tile of the picture instead was checked and rejected: for 8 of the 124
foreground tiles (levels 2 and 8) the front graphic differs from the tile beneath it, so the
tiles would look different where no sprite is near (`tests/render/foreground_test.cpp` lists
them).

## Tests

| Test | What it proves |
|---|---|
| `game_follow_camera` | The controller alone on modelled movement: dead zone, exact drag, the look-ahead (it changes only while the player pushes the camera, by exactly half; a turn inside the zone moves nothing; a stop stops the camera in the same tick), every jump from every resting row, ledges, falls, rides, slopes, flying, the look-around, bounds, locked axes, cuts. |
| `runtime_modern_camera` | Real play with the modern camera requested: every level starts with the player in the picture and the camera inside its limits; runs with jumps and fire, the look-around, drops, deaths and respawns, exits, the locked room and the free cave arrivals of levels 1 and 5, levels 5 and 9, at 320, 464 and 640 pixels; turning the camera off and on in play. Checked every tick: the camera inside the limits of the scroll routines, no step larger than a tile outside a cut, fine X 0 with the camera off. Children of the window-gated spawners appear within 48 pixels of the window and a thrown weapon ends at the window's edge. |
| `scene_coverage` | The scene's sprite list against the simulation's state at every sprite pass (`docs/WIDESCREEN.md`). |
| `render_foreground` | Real play with interpolation at 60 pictures a second (levels 2, 3 and 0Dh; the widescreen simulation with the modern camera): the foreground around every sprite is on top in every picture, and a picture in which no sprite moved equals one in which all did. |
| `headless` oracle scenarios | With the setting off, state, pictures and audio are the original's. |
