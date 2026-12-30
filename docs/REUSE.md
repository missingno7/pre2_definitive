# Reuse inventory

This is the historical survey from before implementation. The current module
boundaries are in [Architecture](ARCHITECTURE.md#definitive-engine-boundaries).

What the enhanced presenter, the app layer and the product shell can lift from the three sibling
projects. Read-only survey; nothing is copied yet. Paths: `RECON` = `D:\Prog\pre2_recon`, `PORT` =
`external/refs/pre2_port` (Python, presentation ideas only), `SKY` = `D:\Prog\skyroads_definitive`.

Reuse class: **V** verbatim C (compile as C11 behind a thin shim; header names file + commit,
see PROVENANCE.md), **A** adapt (port to C++20 and `Scene` types, keep algorithm and constants),
**I** reimplement from the idea (the code is welded to DOS memory or to another language).

## 0. The one structural fact

RECON splits cleanly into a DOS-bound **capture** side and a pure **consume** side.

- Capture (not reusable; its only value is the list of facts it records): `native/draw_game.c`
  (570), `enh_capture.c` (552), `draw_screens.c` (924), `enh_margin.c` (67), `compositor.c`, `c/scene*.h`
  events. It watches DOS draw operations (ring window, page flips, `DW(ds:addr)` reads) and writes
  a `Pre2Frame`.
- Consume (pure functions of `FrameGameView` + `EnhLevel`, no DOS, no SDL; liftable): `enh_render.c` (399),
  `present_motion.c` (92), `presenter.c` (357), `level_regions.c` (346), `settings.c`, `overlay.c`.
  Their input type is `native/frame.h`; the new `Scene` (section 5) should be its native equivalent so
  these files port with renames, not rewrites.
- `enh_render` at 320x200 equals the faithful picture: 22,842 gameplay frames, 0 differing pixels
  (`tests/native/enh_levels.c`, `enh_scenarios.c`). So the new faithful renderer for gameplay IS this
  function, fed from the `Scene`; no ring buffer, page or VGA model is needed.

## 1. Feature inventory

### 1.1 Faithful gameplay rendering from semantic data
- Best: `RECON/native/enh_render.c` `enh_render` (L291), helpers `bits/pass/sprite` (L40-107: mask
  blitter, blink, flash, clipped-flash, mirror, 4 colour passes), `back` (L108 backdrop), `dots`,
  `front_tile`, `hud_pixel/hud` (L136-185). API in `enh_render.h`. Docs: `docs/native-enhanced.md`,
  `native-render-rgame.md` (preserved quirks list: read it before touching sprite code).
- Inputs used (`FrameGameView`): `valid, world_valid, assets, map (row table), camera_x/y,
  shake_rows, fine_scroll, animation[256], paint[240] (20x12 evaluated cells: tile, cls, back_x/y, valid),
  foreground_enabled, foreground[] (cell,tile), hud_frame, hud_elements[]`; `FrameSprite`:
  `frame, mirror, mode, screen_x, screen_y, screen_space, margin_only, id, world_x/y` (the last two only
  for overrides and foreground regeneration); `FrameDot`: `x, y, or_colour, before_sprite`
  (`kind, colour` unused in production; `id/gen/colour` only in the wide variant). `EnhLevel`: map
  dims, `tiles[256][256]` (decoded 16x16, 0 = transparent), `tile_class`, `flags` (0x40 = foreground),
  `animated`, `front`, `backdrop 320x200`, `hud_source`, `cels[1024]` (pixels + coverage + 64K source
  window for reads past a cel), `policy`, `backdrop_period`.
- DOS dependency to replace: everything in `EnhLevel`/`EnhMap` is built by capture from ring/stash
  uploads; in the new engine it comes straight from `assets` (decoded tiles, sprites, backdrop, HUD
  art) plus a per-scene map snapshot (RECON shares unchanged rows, copies only changed rows:
  `enh_capture_level`/`enh_capture_view`). Never "bake" cels against a trial background: RECON keeps
  indexed pixels + clear mask and applies OR/clear explicitly.
- Reuse: **A**, almost 1:1 (indexed arithmetic, no globals; 400 lines). Keep the rear-pass logic for
  `margin_only` and the foreground regeneration. Output = palette indices; palette lookup/black
  margins are the presenter's (margins are literal RGB black, not DAC entry 0).
- Pitfalls: tile paints are semantic state, not derivable from map+animation alone: newly loaded edge
  cells use the raw tile cel until the next animation pass, animation touches 11 rows while edge load
  fills 12, level 9 panels (`DrawLevel9Panel`) patch the visual world without changing collision
  cells (`paint[]` carries it). The camera is the TOP-LEFT pixel; fractional cameras floor. Shake:
  sprite list already includes it; world rows shift and the top rows black. HUD is page-local
  (`UpdateHud` redraws dirty fields only; `BlitHudSpriteGlyph` does not dirty the cache; 23 rows copied,
  24th untouched), so the Scene carries the drawn HUD element list, not score/energy numbers.

### 1.2 Screens rendering (front end, map, intro, tally, game over, credits)
- Best (spec, not code): `RECON/docs/native-screens-wide.md`, `native-render-rscreens.md`;
  code `native/enh_screens.c` `enh_screens_render` (84 lines, shown whole) fed by `draw_screens.c`.
- Inputs: `FrameScreenView`: `kind` (picture/menu/world map/credits/intro/tally/game over), `width,height`,
  `blank, border, colour[16], indexed256`, `pan_x/pan_y`, `revealed[4]`, per-row `origin/mask/count/side_clear`,
  surface/master/font-bank images.
- DOS dependency: total. The authoring surface is a 65536-pixel linear ring with 320-pixel row pitch,
  plane masks (menu background = channels 0/1, text = 2/3), a 640x200 stamped master in four planes.
  The new engine has real screen state machines: reimplement the renderer from the stated rules.
- Reuse: **I** (rules from the doc, plus constants). Rules worth keeping: menu background = contiguous
  ring strips extended symmetrically, text layer stays centred and never leaks into margins, 8-column
  border stays at the right edge; CARTE keeps its right-aligned aperture, widens left, each plane clipped
  by its upload frontier (final upload 632, columns 632..639 never revealed, final pan 639 shows to
  master column 630, never snap to 640); finite pictures/intro/tally/credits centred, sides literal
  black, a full-row clear covers sides with logical colour 0; creators picture stays 640x480;
  all high-res screens keep native size.
- Pitfalls: handoffs (screen<->gameplay) need the gameplay world page regenerated from semantic data,
  never from the faithful pixels (RECON `draw_screens_observe`: world page rebuilt through `enh_render`
  when the first 16x10 clear/iris copy/playfield text starts). Menu pan is a linear origin mod 65536 with
  row-wave jumps: split `dx + 320*dy`, never lerp the wrapped origin; sub-pixel pans = blend floor/ceil
  renders in RGB, text stays at the newer position.

### 1.3 Frame interpolation
- Best: `RECON/native/present_motion.c` `presenter_interpolate` (L7-30); clock/history in `presenter.c`
  `presenter_push` (L73), `presenter_render` (L198; sprite loop L258-262; leaving-sprites L264-286).
  Docs: `native-presenter.md` "Motion and camera". Tests: `presenter_motion.c`, `presenter_purity.c`.
- Algorithm: two consecutive distinct views A, B (distinct = different `sim_frame` or `sim_step`); alpha =
  fraction of logical time between their FIRST display times; for each sprite of B (not screen-space) find
  A's sprite with equal `id` AND `gen` (not screen-space); if moved and distance <= 256 world px emit an
  `EnhPosition{id, lerp(world)}`. B supplies everything else discrete (cel, mirror, pass, tiles, HUD,
  palette, dots). Alpha 0/1 = complete endpoint view, no overrides. Camera lerps unless `camera_cut`,
  epoch change or asset-pointer change. Presentation delay = one gameplay frame
  (`PRESENTER_DELAY_NS` = 3 PIT ticks = 41.194 ms, identical to the new engine's gameplay frame), applied to
  everything when interpolation/smooth transitions is on; never extrapolates.
- Inputs: `FrameSprite.{id, gen, world_x, world_y, screen_space}`, `FrameGameView.{sim_frame, sim_step,
  camera_x/y, camera_cut, level_epoch, assets}`, publication time `t_ns`. Dots are NOT interpolated
  (no consumer of `FrameDot.id/gen` exists yet).
- Dependency to replace: none on DOS; needs the Scene to carry time and `sim_step`. `sim_step`
  counts drawn passes including nested loops (death bounce = 60 steps in one main-loop frame).
- Reuse: **V/A** (60 lines of plain C; port the `leaving_view` logic with it).
- Pitfalls: (1) match by id+gen only, never by displacement; (2) the simulation camera moves in whole
  tiles and culls what the step puts off-screen, so a sprite of A missing in B whose place lies outside
  B's window "left" and must be drawn at its world position and slid out (`leaving_view`), else it
  vanishes with a tile still visible; (3) repeated displays of the same view must keep the time of
  FIRST display; (4) the endpoint convention makes a discrete set change just after alpha 0; (5) position
  overrides must also move the foreground neighbourhood (`enh_render` regenerates it, replaying old
  requests leaves ghosts); (6) screen-space sprites (frame 309) ignore camera and overrides; (7) shake is
  not interpolated, it is in the sprite coordinates already.

### 1.4 Smooth camera
- Best: `RECON/native/present_motion.c` `presenter_camera` (L58-92) + `pre2_present_window` (L31-52).
  Docs: `native-presenter.md`. (PORT `pre2/enhanced/smooth_camera.py`: rigid centred band-drag +
  look-ahead bias; documents measured DOS camera behaviour (park-then-pan, triggers 4/16 cols);
  more elaborate, idea only.)
- Algorithm: target = interpolated player anchor (render slot 1, `world_x - w/2`, `world_y - 88`);
  first-order damp `k = 1 - exp(-dt/tau)`, tau 0.12 s default (0 < tau <= 10), logical dt; then clamp
  with `pre2_present_window` for the region; `level_flags & 4` (forced scroll) follows interpolated
  simulation Y; fixed rooms use the plain simulation camera.
- Inputs: slot-1 sprite `id, world_x/y`, interpolated positions, `camera_cut, sim_frame, level_epoch,
  level_flags, view_w`, the region (1.5). Reseed on: region id change, time going backwards, epoch
  change, player id change, new camera cut (once per `sim_frame`). Repeating a timestamp does not advance.
- Reuse: **V** for the function, **A** for the state struct. The player must be findable in the Scene
  (slot 1 or an explicit `player_id`).
- Pitfalls: integration depends on the sampling sequence (deterministic per time sequence, not per
  rate; fine); shake is never integrated into the camera; do not treat `camera_limit_column`
  (`CameraRightLimitCol`) as an unconditional clamp: `ScrollViewRight` switches to 236 conditionally.

### 1.5 Presentation-only widescreen: margins, backdrop policies, per-level restrictions
- Best: render `enh_render(..., width W, height 200, opt)` with `camera_x = sim_cam - (W-320)/2`,
  window from `pre2_present_window`; policy data in `RECON/native/level_regions.c` (tables
  `presentation_right/rows`, `cave_regions[44]`, `reveals[3]`; `pre2_region_for_view` L259-331;
  `pre2_region_never_visible`, `pre2_region_reveal_visibility` L244). `enh_level_policy` (`enh_render.c` L8):
  playable columns 0..255 by default; level 9 ends playable at column 20 (graphics bank 20..49).
  Widths: `W = ceil(200*aspect/2)*2`, at least 320, at most 2048 (16:9=356, 16:10=320, 21:9=468; pixel aspect
  stays square 320:200 unless the user picks the 6/5 "crt" option).
- Region rules (table = authoritative content, lift verbatim): main rectangles per level (px, y1 from
  MapRows): 00h 4096x784, 01h 2048x1664, 02h 4096x784, 03h 4096x720, 04h 4096x2048, 05h tower 320x2048,
  05h lower 560..1056, 06h 4096x2048, 07h 4096x1376, 08h 4096x1760, 09h 320x192, 0Ah 2560x384, 0Bh 2560x816,
  0Ch 4096x816, 0Dh 4096x336 (content mask; bonus rooms below), 0Eh 320x2768, 0Fh 4096x1344.
  Fixed (320-wide, centred, black sides): 05h tower (flags 06h), 09h, 0Eh, any view with `room != 0`
  and an unmapped lock, the 8 nonzero-gate caves (proven), `level_flags & 2` (X locked, vertical kept).
  The other 36 free-follow cave records are only arrival apertures (`proven_extent = 0`); the presenter
  lets them follow the main region (the original's own idle look pans past them). A rectangle narrower
  than the view is centred with literal black; otherwise the window rests at the edge. An unsmoothed
  320x176 endpoint that panned into void keeps its exact aperture (parity beats reframing).
- Margin objects (`enh_margin.c`, 67 lines): only SLEEPING directional terrain sources (16 records at
  `9107h`, stride 15: `+Eh == 0`, `+7 >= 0`, `+6 & C0h == 0`, type != 8, not already in the draw list,
  some coverage outside the 320x176 window), appended as `margin_only` sprites with id
  `0x80000000|ordinal`, gen = level epoch, drawn BEHIND regular sprites and never over pixels inside
  the original window. The 70 float/pickup sources are rejected (59 Y-changing activations measured);
  no enemy type is admitted. Accepted pop-ins per level are tabulated in `native-widescreen.md`.
- Backdrop policy (`enh_render.c back`, L108): black | mirror (period 640) | stretch; levels with an
  audited seamless picture wrap by `backdrop_period` = 320 instead: 0,1,2,7,8,9,0Eh; user policy for
  3,4,5,6,0Ah,0Bh,0Ch,0Dh,0Fh. Backdrop is SCREEN-FIXED: tiles of class 1 sample it at a coordinate
  corrected for camera differences (L326-331). Vertical outside its 200 rows = black.
- HUD (see 1.9). Dependencies on DOS: `enh_margin_capture` reads `DW(source+..)` from the DATA segment:
  the new engine must publish the 16 terrain records and the frame-size/hot-spot tables into the Scene.
- Reuse: renderer **A**; `level_regions.c` tables **V** (data) / functions **A**; `enh_margin.c` **I**
  (logic documented above; reads simulation state, so it runs in the game layer at scene-build time).
- Pitfalls: the 320x176 simulation window NEVER widens here (`view_w == 320`; actors outside the draw
  list are not activated or synthesized; foreground requests from extras stay outside the window when
  overrides are active); `enh_margin_capture` is off when the simulation variant is on; culled actors
  pop in at the original edge (expected). 0Dh: do not import a 149-px cap; earthquake staging bank rows
  [21,25)/[21,27) (x 58..62, 44..48, 176..180 tiles) stay hidden in ALL phases (phase inferred from
  the immutable initial map vs published map). Level 5 lower band: arrival row 114 is not a top clamp.

### 1.6 True-widescreen gameplay variant (changes the simulation; opt-in `GameConfig` option)
- Best: `RECON/c/view.c` (97 lines: aperture/regions), `c/view.h`, `c/pools.[ch]` (growth pools),
  `native/level_regions.c` `pre2_region_policy` (simulation limits), consumers listed below.
  Docs: `native-widescreen.md` (whole), `native-host.md`.
- Rules: width 320..640 step 16, height stays 176; chosen before level entry, latched per level;
  demos, attract mode, tally, exit and game over use 320 (`pre2_view_stage`). Follow thresholds are
  measured on the original 20-column window centred in the wide view (`inset = (cols-20)/2`):
  `follow_center=inset+10, start 4/16, stop 5/15, idle look 2/17, entry pan threshold cols/2+2`.
  Sites that consult the view (to port into the sim as `cfg.view`): `effects.c` 335-337, 430-436;
  `level.c` 478-487, 542-548, 608, 1136-1154 (cave region + camera clamp), 1310-1316, 1444-1465, 1523-1524;
  `objects.c` 144-148 (activation margin 2), 192-193, 334, 662-671, 850-855, 1007; `player.c` 276, 324-328,
  490, 1028-1030. Approach spawner near limit and pickup left edge follow the width; ring spawner
  (`SpawnChildOnPlayerBox`) stays as authored.
- Pools (`pools.c`): original 12 children, 32 bursts, 20 projections, 16 debris, 20 points, 7 terrain;
  wide growth up to children 128, bursts 256, debris 128, points 256, projections 70, terrain 16; records never
  move; at the debris maximum allocation returns FFFFh and the caller skips the lifetime adjustment (original
  stale-pointer quirk kept in compatibility mode only). Original overflow quirks stay in 320 mode.
- DOS dependency: heavy (`DW/DB` offsets, DATA tail B200h..DB75h reserved, canary DB80h..DB8Fh).
  New typed pools make this simpler: growth = `std::deque`/fixed capacity table with the same maxima.
- Reuse: **I** (read the sites, re-derive each edit against the typed routine; constants **V**).
- Pitfalls: variant timing differs (semantic sprite work has zero bus cost): different digest
  (`469af867632dfdf5` vs `b32fdf580ab9c3b9`), so exclude from lockstep as ARCHITECTURE says. Sim region
  callback holds conservative limits for 01h/03h/0Ch (124/140/140) that are NOT the header values
  (108/236/236): do not copy them. Identity stride is 2048 slots in the variant (see section 2).
  Only locked screens are rooms; free-follow arrivals keep the requested width. Camera bound must stop where
  the wide view reaches the arrival's right edge. Measured: active children beyond x320 in levels 0..4,6,8.

### 1.7 Smooth transitions
- Best: `RECON/native/presenter.c` `presenter_render` L215-350 + `same_transition/same_step` (L97-110),
  `mask_steps` (L123), `scroll_steps` (L136), `rgb/expand` (L35-41); renderers `enh_render_surface/_iris/_hud`
  (`enh_render.c` L186-290); capture of the semantic sources in `enh_capture.c` (DOS-bound). Docs:
  `native-presenter.md` "Transitions", `native-enhanced.md` "Native gameplay pages".
- Kinds (`FrameTransition.kind`): 1 iris, 2 column reveal, 3 staggered wipe, 4 palette fade, 5 map scroll.
  Fields used: `kind, phase, step, steps, cx, cy, radius` (kind 5: `cx,cy` = published scroll x/y).
  Compatible pair = same kind, phase, steps, epoch, format; step non-decreasing.
- Behaviour: iris = native world + accumulated blackout spans (head/run/tail arithmetic incl. the aligned
  run decrement and unaligned over-clear, row-crossing, retained slot-0/1 sprite redraw), smoothing = true
  circle between steps; column reveal = original column `floor(x*20/W)`, smooth = one centre-out curtain of
  half-width `(step+adv)*W/20`; wipe = 10 rows/step from top (row 0) and bottom (row 166), nine stages,
  full rows extend to both edges; fade = per-entry lerp of expanded RGB (`(c<<2)|(c>>4)`) only when the
  indexed image is unchanged; map scroll = bilinear only if the overlap is an exact translation, else
  keep the faithful frame (fallback bit 4).
- Dependency to replace: the destructive pages (`EnhSurface`: retained source world, per-row cleared
  intervals, column selection, post-blackout sprite pass) are reconstructed from DOS blackout events. The
  new engine knows the transition state directly: Scene gives `kind/phase/step/steps/centre/radius`
  and the world scene of both sides; spans can be generated analytically from `radius` with the 65-point
  integer sine table (RECON repeats it for margins, incl. its stale next-point equality sentinel).
  PORT `transition_controller.py` (CLOSE/COVERED/OPEN phases, wall-clock durations 1.2 s iris, 0.4 s vfade,
  0.4 s curtain, anchored to original progress as a floor) is an alternative present-time design; RECON's
  logical-time sampling is the one that never shows an unpublished destination.
- Reuse: presenter logic **A**; surface/span model **I**.
- Pitfalls: destination is the page already drawn, never a future camera/map; column 0 of the original
  reveal is untouched, first middle strip is repeated (320 exact, wider = same progress); circle masking
  includes the HUD rows; in wide layouts redraw the HUD strip from its pre-iris state and cut with the
  circle (the original blacks spans out of the 320 strip, which moved fields cannot map back); iris centre
  excludes shake; no blending across phase/level/format boundary; the entry curtain runs under a black DAC
  (do not colour it with a later palette in production).

### 1.8 Camera cuts and fixed rooms (cross-cutting)
- `camera_cut` is set on the first view after `SCENE_GAME_CUT` (cave/room change, arg 0: ids KEPT; respawn/`EnterLevelView`, arg 1: ids
  RESET) or `SCENE_GAME_LEVEL` (epoch++), per display page. It suppresses interpolation, smooth camera and overrides, as do epoch/asset changes.
  Fixed room = `room != 0`; `level_flags & 2` no H follow; `& 4` forced V scroll (follows interpolated Y).

### 1.9 HUD layouts
- Best: `enh_render.c` `hud` (L163), `hud_field_offset` (L159), `hud_pixel`; `FrameHudField` +
  `frame_hud_field_x[]` = {0,64,192,256,320} in `frame.h`. Modes: `ENH_HUD_NONE, LEFT, CENTRE, RIGHT,
  ANCHORED` (default).
- Anchored: whole FIELDS move, never glyphs: lives 0..64 keeps the left corner (offset 0), score 64..192
  straddles the centre and stays centred (offset (W-320)/2), energy 192..256 and BONUS 256..320 keep the
  right corner (offset W-320). Gap columns = plain bar pattern (the only element that repeats); labels and
  icons never repeat. Every element records its field at capture.
- Inputs: `hud_elements[]` {x, y, clip x0..y1, index, kind (0 art/label, 1 BONUS, 2 glyph, 3 digit, 4 sprite
  letter/item, 5 frame pattern, 6 clear), field}, `hud_frame`, `EnhLevel.hud_source` (HUD art in the 64K
  source: `0x7B0` bar, `0x7D1` bonus, `0x1610+idx*96` glyph 2x12, `0x1C70+idx*88` digit 2x11), item cels
  (`0xF1+idx`). Layout: HUD = bottom 24 rows of the 200-row output; 176 playfield rows.
- Reuse: **A**. Tests: `enh_hud.c`, `enh_hud_levels.c` (checks at 640 every field equals its 320 pixels
  moved as one piece, every gap column plain bar).
- Pitfall: the earlier per-glyph rule split the score's last two digits; fields only. Ordinary level entry
  resets both HUD pages (mode 0Dh); bonus loads skip that reset.

### 1.10 Settings and overlay
- Best (shape): `SKY/src/app/settings.hpp` (212: record, JSON, `keep_file` for newer versions, unknown keys
  kept and written back, atomic write through `core/file_io`), `settings_menu.hpp` (165: `setting_row(SettingId,
  Settings&, display_hz, store)` one case per setting = one place), `settings_view.[hp]` (92+271: modern panel,
  shared by launcher page and in-game centred panel, mouse/touch/keyboard, slider rows, disabled rows with
  reason), `ui_canvas.[hc]` (176+334: software RGBA canvas, integer-scaled public-domain VGA 8x8 font).
- Best (content): `RECON/native/settings.[ch]` (232) key set and parsing rules, `overlay.[ch]` (127) tab
  layout (Display, Enhancements, Audio, Experimental), `docs/native-host.md` table.
  Keys: `mode` faithful|enhanced|widescreen, `aspect` 16:9|16:10|21:9|window, `interpolate`, `smooth_camera`
  (implies interpolate), `smooth_transitions`, `hud`, `backdrop`, `wide_sim` off|auto|320..640,
  `fullscreen`, `window_scale` 1..6, `vsync`, `frame_cap` 0..1000, `integer_scaling`, `pixel_aspect`
  square|crt, `volume`, `mute`, `performance`.
- Rules to keep: precedence defaults < JSON < CLI; CLI overrides are run-only, only the field edited in the
  overlay is saved; invalid known value falls back per key, siblings survive; 64 KiB / depth 32 limits; no
  save at exit; true widescreen takes effect on next boot (labelled "changes gameplay"); F10 toggles (F1 is
  the game's); menu consumes keys before PC scan-code generation; pausing freezes the logical clock with no
  catch-up (`HostClock`), audio paused, no mouse to game; presentation edits rebuild the presenter and seed
  it with the last 32 publications.
- Reuse: SKY **A** (best base; drop SkyRoads rows), RECON key set **V** as data, RECON `overlay.c` 3x5 font
  **not recommended** (SKY's 8x8 font, scalable, readable). `tests/native/settings_json.c`, `overlay_model.c`,
  `overlay_pause.c` list the cases to port.

### 1.11 Touch controls
- Best for gameplay (platformer): `PORT/pre2/native/touch.py` (299 lines, pure math, no pygame):
  `TouchControls` (floating hidden analog stick in the left zone: dead zone + per-axis threshold -> L/R/down,
  up only while BASH held so slopes never jump; JUMP and BASH round buttons on the right; `Layout` derived
  per frame from window size with `unit = min(w,h)`, top band reserved) and `MenuGestures` (event-driven tap
  = fire, vertical swipe = up/down on the mode-select map only). Docs `PORT/docs/android.md` (controls table,
  Android lessons). **I** (Python -> C++, ~300 lines, semantics fully documented).
- Best for UI/overlay: `SKY/src/app/touch_gestures.hpp` (279: tap, double tap, long press = right click, one/
  two-finger scroll with fling, pinch zoom, dp scaling, pointer mode) and `android_touch_controls.hpp`
  (212: normalized thresholds, tap timeout, overlay hot corner, contacts map keyed by pointer id): **A**.
  Both are pure and SDL-free (belongs in `app`); `platform` turns SDL finger events into plain structs.
- Pitfalls (from PORT): poll-based tap recognisers drop taps whose down+up arrive in the same frame, use
  edge-driven recognition; one fire pulse per tap so a held finger cannot cascade screens; the press-1/2 tap
  sends `1`, not fire, so the carried fire does not confirm the next screen; Android Back must be trapped
  (`SDL_ANDROID_TRAP_BACK_BUTTON`) and open a pause dialog that freezes the tick; immersive-sticky fullscreen
  must be re-asserted on resume; touch builds default the enhancements ON (no F10 on a phone).

### 1.12 Gamepad
- RECON host: none. Best: `SKY/src/platform/platform_input.cpp` (596): `SDL_EVENT_GAMEPAD_ADDED/REMOVED`, `open/close_gamepad`,
  `handle_gamepad_button/axis`, semantic actions. **A**; input must still enter only through the `Game` input log.

### 1.13 Packaging, CI, Android, product shell
| Piece | Best source | Reuse |
|---|---|---|
| Release ZIP (Windows) | `SKY/tools/package_release.sh` (101): clean Release build, stage only listed files, licences folder, refuses unlisted files (never game data), version from `--version`, ZIP | A |
| Linux tar.gz | `SKY/tools/package_linux.sh` (142), `docs/release/LINUX.txt` | A |
| Pinned deps | `SKY/tools/bootstrap_deps.sh`, `third_party/packages` (SDL3 3.4.10 + ANGLE + zlib); RECON `metadata/sdl3.json` pins 3.4.16 | A (pick ONE SDL; drop ANGLE/GLES: pre2 presents an indexed->XRGB texture, recon `sdl_host_show`) |
| Version stamp | `SKY/cmake/build_info.cmake` (`-modified` suffix when tree dirty) | V |
| CI | `SKY/.github/workflows/ci.yml`: Linux headless (`-DAPP=OFF`, ctest `-L unit`) + Windows MinGW; matches the `PRE2_BUILD_APP` option | A |
| Release | `SKY/.github/workflows/release.yml`: manual/tag/path-triggered PR check, builds both, tag -> DRAFT release with SHA256SUMS and notes template | A |
| Android | `SKY/android/` (README 172, Gradle 8.14.3, AGP 8.13.0, NDK 27.0.12077973, CMake 3.22.1, arm64-v8a, minSdk 21, compile/target 36, SDL3 AAR pinned by SHA-256, build fails on mismatch, `SkyRoadsActivity.java` passes `--library` dirs, debug only, no data in APK, local-only bundling warning) | A |
| Android data | SKY: external `Android/data/<pkg>/files/games`; PORT: scoped-storage failures (adb-pushed files invisible to the app process on Android 13+; fix = SAF picker importer into internal dir) | I (combine both) |
| User folders, log, packaged assets | `SKY/src/platform/{user_folders,app_log,packaged_assets}.cpp` (pre2_definitive already has `app_log`, `user_folders`) | A |
| Docs shape | `SKY/README.md`, `docs/PROVENANCE.md`, `THIRD_PARTY.md`, `docs/release/*` | A |
| Display layout | `SKY/src/render/gpu/presentation.hpp` `make_viewport_layout` (pixel aspect, content vs central logical rect), RECON `sdl_host_show` letterbox + `integer_scaling` | A |

Also RECON `host/sdl_host.c`: window-subsystem exe, assets lookup (exe dir, `assets/`, cwd, `./assets`, message box), prefs via `SDL_GetPrefPath`
(L73-89); audio output stage (7 Hz DC blocker, 60 ms cushion, rate ratio within 0.5 %, drop beyond 250 ms; L200-234). RECON runs the simulation on a
worker thread with a bridge mutex; the clock-driven `Game` can instead be advanced and rendered in one loop.

## 2. Identity and generation scheme (what `Scene` must reproduce)

Sprites (`RECON/native/draw_game.c`):
- `slot` = render-slot index 0..115 (record address `RenderSlots + slot*18`; slot 0 topmost, slot 1 = player).
- `id = generation[slot] * 128 + slot` (default) or `* 2048 + slot` (wide variant, extension slots at
  `116 + role*256 + index` where role order = child, burst, projection, debris, point, terrain). `gen`
  = `generation[slot]`; ids are never reused for a different instance because gen only grows.
- `generation[slot]++` and `alive[slot] = 1` the first time the slot is drawn while `!alive[slot]`.
  `alive[slot]` is cleared when: (a) `SCENE_GAME_ALLOC` (a pool allocator hands out the record: child,
  burst, debris, point, even if never displayed); (b) the record's frame word (+4) is FFFFh at the start of a
  sprite pass (free); (c) the owner field changed: child slots 11..22 compare record `+6`, the two projected
  lists (`0x52E8..0x5450`, `0x5570..0x55EE`) compare `+9`, checked both at pass start and per sprite;
  (d) respawn / level entry (`SCENE_GAME_CUT` arg 1) and level load (`SCENE_GAME_LEVEL`) clear all `alive`
  (level load also bumps `level_epoch`). Cave/room cut with arg 0 keeps identities. Animation changes
  (walk, blink) do NOT bump gen.
- Margin sources: `id = 0x80000000 | ordinal` (ordinal 70..85 for terrain), `slot = 0xF000+ordinal`,
  `gen = level_epoch`; skipped on any id collision.
- Dots (wide variant only): 64-bit `id = gen<<32 | kind<<28 | source<<4 | piece`; point dots: gen bumps on each
  emission from that point record (reuse), per record index < 256; flies: gen per fly (20), bumped when the
  record becomes alive again after the 55AAh free sentinel; flakes: gen = level epoch (kind 2), `piece` = row*8+bit.
  In default mode dots carry id 0, gen 0.
- Per-level state: `sim_steps` counter (`sim_step`), `epoch`, `cuts[2]` per page.
Native equivalent: each pool record gets a `u32 generation` incremented in the allocate/free/owner-change
routine itself (the simulation, deterministic, no dependence on which frames were drawn), `id = (gen<<11) | slot`
with fixed slot ranges per pool role so that growing a pool never renumbers other roles. The original's
"(a) never-displayed allocation" case is the important one: bump on allocation, not on first display.

## 3. Which algorithm uses which fields (index)

| Algorithm | `FrameGameView` | `FrameSprite` | `FrameDot` | `FrameTransition` |
|---|---|---|---|---|
| `enh_render` (world) | valid, world_valid, assets, map, camera_x/y, shake_rows, fine_scroll, animation, paint, foreground(_enabled/_count), sprite_count, dot_count, view_w (HUD) | frame, mirror, mode, screen_x/y, screen_space, margin_only, id, world_x/y | x, y, or_colour, before_sprite | - |
| `enh_render_hud` / `hud` | hud_count, hud_frame, hud_elements, assets | - | - | - |
| `presenter_interpolate` | camera_x/y, camera_cut, level_epoch, assets, sprites | id, gen, world_x/y, screen_space | - | - |
| leaving-sprite pass | camera_x/y, view_w, assets->cels (cel w,h) | id, gen, frame, screen_x/y, screen_space, margin_only | - | - |
| `presenter_camera` | sim_frame, level_epoch, camera_cut, level_flags, view_w, + region inputs | slot==1 (player), id, world_x/y | - | - |
| `pre2_region_for_view` | level, level_flags, room, camera_x/y, camera_limit_column, view_w, assets->rows, map vs assets->map (0Dh phase) | - | - | - |
| transitions (`presenter_render`) | surface, level_epoch, camera_x/y, sim_frame, hud_* | slot 0/1 for iris keep-visible | - | kind, phase, step, steps, cx, cy, radius |
| `enh_margin_capture` | camera_x/y, shake_rows, level, sprites' slot | slot (ownership test) | - | - |
| presenter history | sim_frame, sim_step, level_epoch, valid, world_valid, hud_* | - | - | whole struct (same_step) |
Unused by every consumer: `FrameGameView.level`/`camera_limit_row` beyond region tables, `hud[320*24]` (test reference only),
`FrameDot.colour` and `FrameDot.gen` (no consumer yet), `FrameSprite.slot` except player lookup.

## 4. Tests that are the evidence (port the schedules, not the harness)
`RECON/tests/native/`: `enh_levels.c`/`enh_scenarios.c` (16 level + 6 scenario schedules, 0 pixel diffs), `enh_wide.c` (111 synthetic +
1,005 real wide cases), `enh_effects.c` (551 dots, 1,856 foreground requests), `enh_hud*.c`, `enh_transitions.c` (59 iris, 1,911 destructive
pages, 148,518 zero-fallback samples at 320/356/640), `presenter_motion.c` (ids, gens, cuts, teleport guard), `presenter_purity.c` (386,040
renders at 60/144/240 Hz leave the game unchanged: port this one first), `regions_*.c`, `wide_*.c`, `settings_json.c`, `overlay_*.c`.

## 5. Data the new `Scene` must carry (consolidated)

Header (per published step):
- `t_ns` (logical time of production), `sim_frame`, `sim_step`: interpolation clock; distinct views = distinct (frame, step).
- `level`, `level_epoch` (+ shared immutable level bundle pointer): asset/map generation, cut detection.
- `camera_x/y` (CameraCol*16, CameraRow*16+FineScroll), `fine_scroll`, `shake_rows`, `view_w`(=320 unless variant)/`view_h`(176).
- `camera_cut` (bool), reason (room / respawn / level): suppress interpolation and reseed smooth camera.
- `level_flags` (mask 2 no H follow, 4 forced V scroll), `room` (ScrollFollowGate), `camera_limit_column`, `camera_limit_row`.
- `valid`, `world_valid` (false on clear/tally/black surfaces), `blank`, `foreground_enabled`.

World:
- Map snapshot (row-shared, copy-on-write rows) + tile animation table `animation[256]` + 240 `paint` cells (tile, class,
  backdrop origin, valid): edge-load/stale animation/level-9 panel truth.
- `foreground[]` requests (cell, tile) for the original aperture (regenerated outside it).
- `sprites[]` in draw order: `slot, id, gen, frame, mirror, mode (0 blink-off clear, 1 normal, 2 flash), world_x/y,
  screen_x/y (already including shake), screen_space, margin_only`. Capacity 1024 (wide 627 logical max).
- `dots[]` with `before_sprite` ordinal, x, y, `or_colour`, kind (+ id/gen for variant): colour OR in sprite-relative order; capacity 1024.
- Margin sources: 16 terrain records (position, frame word, type/state bytes) + frame width/height/hot-spot tables, or
  precomputed `margin_only` sprites (recommended; the render layer cannot read `GameState`).
- Weather/dot sources are consumed points: positions must be captured before the record is freed.

HUD: `hud_elements[]` (kind, index, x, y, clip rect, field) in page order + `hud_frame`; page-local, built at the `UpdateHud`/glyph/copy/clear sites.

Palette/fade/transition: `palette[256][3]` 6-bit + `pel_mask`; `transition {kind, phase, step, steps, cx, cy, radius}` plus,
for kinds 1-3, the destructive-page description (source world ref, cleared row spans or enough to regenerate them, column
mask, kept slot-0/1 sprites) or the data to compute it; for kind 5 the semantic world-map layers (map vs overlay) instead of RECON's
whole-image translation test; `blank`+`border` colour.

Front-end screens (`ScreenView`): kind, size (320x200, 640x350/480), picture id/pixels, font banks and glyph layers, menu
background origin and text, `pan_x/y`, `revealed[4]`, `colour[16]`, `indexed256`, per-row aperture and `side_clear`, epoch for
pair compatibility. Plus HUD-less world page for handoffs.

Identity: pool generation counters as in section 2; `player_id` (slot 1) explicit.

Not needed in the Scene (the old model carries them only because of DOS): faithful index image, `hud[320*24]` strip, page/ring
addresses, VGA registers.

## 6. Licensing (checked 2026-12-08)

| Repo | Author / remote | Licence statement | Consequence |
|---|---|---|---|
| `pre2_recon` | git author `missingno7`, github.com/missingno7/pre2_recon | NONE: no LICENSE, README has no licence text; says assets and DOS tools are private local inputs. `toolchain/` holds TASM/TLINK/NASM (NASM-LICENSE.txt), msys DLL: never copy | author's own presentation code (native/, host/) may be reused; add header + commit hash per PROVENANCE. `src/*.ASM` and `c/` derive from Titus' program: treat as skyroads "part 1" (no licence granted, never ship tables as new code) |
| `pre2_port` | same author, github.com/missingno7/pre2_port | NONE found (no LICENSE, none in README/pyproject). Vendors `nuked_opl3` (LGPL per its own docs `docs/architecture/third_party.md`), `dos_re` as submodule (absent in clone), `icon.png` = game sprite 227 | ideas only; do NOT reuse `icon.png` (derived from game art) or any vendored code |
| `skyroads_definitive` | same author, `LICENSE` 3 parts | Part 1 reconstructed original: no licence (Bluemoon freeware); Part 2 everything written for the project: MIT, "copyright (c) 2026 missingno7" (app, platform, shell, tools, CI, Android, docs); Part 3 third parties. `docs/PROVENANCE.md` maps every directory to a part | app/platform/packaging/Android/CI are MIT: reusable by the author freely; mirror the three-part LICENSE + PROVENANCE + THIRD_PARTY structure |
| `blues` (cyxx) | external ref | none identified (PROVENANCE.md): no code copied | keep |

Third-party components to document in a future `THIRD_PARTY.md`: SDL3 (zlib; RECON pins 3.4.16, SKY 3.4.10 + Android AAR
pinned by SHA-256), VGA 8x8 font from SeaBIOS `vgafonts.c` (public domain; `SKY/third_party/font8x8`), Nuked OPL3 (LGPL 2.1+,
shipped as its own DLL/`.so`, only if OPL music is ever added: pre2 uses tracker music so not needed), ANGLE/GCC runtime/winpthreads/zlib
(only if the GLES path is copied; a software SDL texture path avoids them), Gradle wrapper / AGP (Apache 2.0). RECON's overlay font
is a self-authored 3x5 bitmap (no external font assets). No font file is bundled by any of the three projects other than the VGA 8x8.
Game data (`*.SQZ`, `*.TRK`) is never part of repo, APK or release (SKY packaging scripts enforce an allow-list; PORT's buildozer
excludes `*.SQZ/*.TRK`).
