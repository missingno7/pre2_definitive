# The follow camera (setting `smooth_camera`)

The original moves its camera in whole tiles: it parks while the player crosses most of the
screen, then pans 16 pixels a frame until he is near the other side. Vertically it scrolls when the
feet leave rows 3 to 9 of 11 and runs until they reach a target row. That camera is part of the
game (what is active, what is drawn and where the player dies depend on it) and stays exactly as
it is.

`smooth_camera` puts a second camera on top, for the picture only: a dead-zone camera made for
this game's movement. The simulation does not know about it. Turning it on or off changes nothing
that is simulated, in the classic simulation and in the widescreen simulation alike: demo
recordings, passwords, scores and random numbers are the same with either camera.

It replaces the earlier smooth camera (an exponential follow towards the player's centre with a
`camera_tau` lag), which recentred all the time and lost objects at the edges of the picture.
That camera and its setting are gone.

## Three separate jobs

| Job | Where | What it knows |
|---|---|---|
| **Where the camera is** | `src/render/follow_camera.*` (`follow_step`) | One simulation view (one gameplay tick, 24.28 a second): the player's position and state, the limits. A pure function of the previous state and the view. No time, no refresh rate. |
| **What the world holds around the simulation's window** | the simulation's recording (`src/game/present_sprites.cpp`, `present_effects.cpp`; `docs/WIDESCREEN.md`) | Every sprite and point within `reach_x` / `reach_y` of the window, whether or not the original's sprite pass drew it. |
| **How a picture between two ticks looks** | `src/render/presenter.cpp`, `src/render/faithful.cpp` | The camera and every moving sprite are interpolated linearly between the two views with one and the same fraction, and the complete world-to-screen position is rounded once. |

Because the camera is decided per tick and only interpolated between ticks, a picture for a given
logical time is the same at 60, 120, 144 or 240 pictures a second, and nothing in the camera
compensates for the tick rate with damping. Because a dragged camera moves by exactly the
player's displacement of the tick, the interpolated player stands still in the picture to the
pixel while the world scrolls.

## Behaviour

All values are in `src/render/follow_camera.hpp` (pixels at the original scale).

**Horizontal.** A dead zone centred in the view: 20 % of the view's width, at least 64 pixels
(the 320 view) and at most 128.

| View width | 320 | 356 | 468 | 640 | 852 |
|---|---|---|---|---|---|
| Zone | 64 | 72 | 94 | 128 | 128 |

While the player's X is inside the zone the camera rests. When he crosses an edge the camera
moves by the excess, so he stays on that edge. When he stops, the camera stops in the same tick.
After a turn he walks across the zone before the camera moves the other way. There is no
recentring and nothing that could overshoot.

**Vertical.** The camera frames the body, a fixed 16 pixels above the feet (not the sprite's
current cel). The rows below are body rows of the 176-row play field; a 200-row field (no HUD)
moves them down by 12.

| State | Band (rows) | Why |
|---|---|---|
| standing, walking, riding a platform | 88..120 | steps, slopes and rides move the picture only once the body leaves the band; on its edge the camera follows exactly, so the player stands still in the picture during a ride |
| jumping, falling | 20..120 | the top is the highest jump (64 pixels) above the ground band's top: no jump from a resting place moves the picture |
| a fall deeper than 24 pixels below where the player left the ground | the bottom rises from 120 to 72 over the next 96 pixels of depth, at most 4 pixels a tick faster than the player | the picture shows where he is falling to (88 rows below the feet in a long fall) |
| flying (the hang-glider) | 72..104 | the same room above and below |

When the body is outside its band and its own motion does not close the gap (a landing on a
higher ledge, the end of a long fall, a limit that let go), the rest is closed in one glide of
whole pixels: up to 6 a tick, starting gently and braking evenly onto the band's edge.

| Case | Camera motion after the landing |
|---|---|
| ledge 16 / 32 / 48 pixels higher, from the band's top | 7 / 10 / 12 ticks |
| step down 16 to 48 pixels, fall of 48 or 100 pixels | none (the camera was dragged during the fall) |
| fall of 300 / 800 pixels | 10 / 14 pixels back up over 5 / 6 ticks |

**The idle look-around** of the original (keypad 5, or left and right together, while standing)
moves this camera too: 16 pixels a tick in the direction faced until the player is 40 pixels from
the opposite edge, and back when it ends.

**While the player is not under control** (the death bounce, the level exit) the camera holds
still.

## Limits and cuts

The camera is kept, in this order, inside:

1. **The simulation's own camera where the game depends on it.** A locked cave room shows the
   original fixed screen (centred in a wider picture). A level without horizontal follow keeps the
   simulation's X; a forced vertical scroll (the tower) keeps its Y, because the player dies when
   he leaves that view.
2. **The authored region** (`src/render/regions.*`): level edges, the columns a level uses, cave
   rooms. A region smaller than the view is centred with black around it.
3. **The level's camera band** (`GameplayScene::camera_band_row`): rows the original camera
   cannot show while the player is above the band (levels 5, 8 and 0Dh) stay hidden.
4. **The scene's coverage** (`reach_x`, `reach_y`): the camera never shows a part of the world
   for which the scene's lists are not complete. With the default configuration the reach (1728
   pixels to the sides, 176 above and below) is far more than the camera ever needs, so this is a
   guarantee, not a visible limit.

A level start, a respawn at a checkpoint, a cave entry or exit and a change of region are cuts:
the camera is placed anew (the player in the middle of the zone and of the ground band, then the
limits), with no glide from the old place. The picture behind a wipe or a curtain is already at
its new camera when it is revealed.

## The picture

The presenter keeps the follow camera of every simulation view in its history (a view is a new
simulation step, or the image revealed after a respawn or cave wipe, which keeps the step). A
picture between two views interpolates the two cameras with the fraction the sprites use (a
multiple of 1/65536, so all positions are exact binary fractions). Every world position becomes
a screen position once: `floor(world - camera + 0.5)`. Tiles, dots and the foreground are drawn
from the raster camera `ceil(camera - 0.5)`, for which that rounding of a world position is
exactly `world - raster camera`, so a sprite that does not move stays on its tiles.

- **Camera shake** is one jolt of the camera per tick: the world, the sprites, the points and
  the foreground move down by `shake_rows` together, in front of the backdrop (which is fixed to
  the screen and stays), with no black band. The original shifts its image and leaves the
  foreground tiles and points where they were.
- **Snow flakes** are a screen-space field (the original's 320x175 field, tiled in both
  directions over the wider or taller picture); they do not move with the camera.
- **The foreground** is drawn again for every listed sprite (the simulation's own replay covers
  its window only).
- **Transitions** keep the camera of the view before them. The wipes and the column reveal work on
  the rows and columns of the whole picture; the iris is centred where the original centres it,
  moved by the camera, and blacks everything outside the circle.

## What a camera of the picture's own cannot change

The simulation keeps its window. A few of its rules are tied to that window and now happen at a
place that is not the edge of the picture. None of them makes a sprite flicker or leaves a hole;
they are rules of the game seen from another camera. `tests/runtime/scene_coverage_test.cpp`
checks that the scene is complete; the list below is what the simulation itself does.

| Rule of the simulation | What the follow camera shows |
|---|---|
| Enemies of the "spawn when visible" kinds wake when their record comes within two tiles of the simulation's window. | Farther out they stand at their place in their first pose and start moving when the simulation's window reaches them. |
| A child that was not drawn and is farther than 320 pixels from the player (300 vertically) is put back to its record or retired. | It is shown until then; a put-back enemy reappears at its starting place. |
| A thrown weapon that the simulation did not draw is freed in the next tick. | It ends at the simulation's window edge, which can be inside the picture. |
| Spawners that work from the player's position or the window's edge (kinds 0, 11, 12). | Their objects can appear inside the picture near its edge. |
| The player dies more than 20 columns or 11 rows from the simulation's camera. | Unchanged; in play the simulation's camera follows him, and where it does not (locked rooms, the forced scroll) the picture shows the simulation's view. |

The same holds for a wider picture of the classic simulation (`docs/WIDESCREEN.md`). The
widescreen simulation (`docs/WIDESCREEN_SIMULATION.md`) widens the simulation's own window and
with it the area in which these rules apply.

The centred zone shows less of the level ahead of a running player than the original camera does
at 320 pixels (128 pixels instead of about 230, because the original parks him near the trailing
edge); a wider picture gives that room back.

## Developer overlay

`--camera-debug` draws the camera's state over the gameplay picture: the horizontal zone, the
bands and the fall line, the body anchor, the simulation's window, the coverage and the region,
and a box for every sprite (drawn by the simulation's pass, or a margin sprite).

## Tests

| Test | What it proves |
|---|---|
| `render_follow_camera` | The controller alone on modelled movement: dead zone, exact drag, every jump from every resting row, ledges, falls, rides, slopes, flying, the look-around, limits, cuts. |
| `scene_coverage` | The scene against the simulation's state at every sprite pass: every occupied render slot within the reach is listed exactly once; the simulation runs the same with and without the capture. Classic and widescreen simulation. |
| `render_camera_play` | Real play through the presenter (levels 0, 1, 4, 5, 7 and 0Dh, classic and widescreen simulation, 320 to 640 pixels wide) at 60, 72, 120, 144 and 240 pictures a second: the same camera and picture at the same time, the camera inside the coverage and the region, the player still to the pixel while dragged, still sprites on their tiles, no camera motion in a standing jump, a camera at rest when the player is, nothing vanishing and coming back inside the picture, the weapon fixed to the player. |
