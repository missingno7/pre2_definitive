// Present: the drawing routines that carry gameplay and fill the Scene: the sprite
// pass (DrawSpriteObjects: visibility, drawn bit, blink, flash, SpritePassCounter), the displayed
// tile grid (ring painting, scrolls with their edge loads, overlay redraw, the ring window copy),
// foreground requests, effect particles / fireflies / wind and flakes (motion, RNG, plots), the
// HUD and the tally panel, the palette (set and fade steps), the random generators.
// Recon sources: c/render.c, c/sprites.c, c/level.c (HUD, particles, fireflies), c/player.c
// (StepPaletteFade, RedrawTileIfVisible), c/system.c (SetLevelPalette).
// Only the routines other modules or the runtime call are declared; docs/ROUTINE_MAP.md lists all.
#pragma once

#include <array>

#include "core/int.hpp"
#include "game/scene.hpp"
#include "game/tables/refs.hpp"

namespace pre2 {

struct Sim;

// ---- random generators ---------------------------------------------------------------------------

// NextWindRandom (cs:39DF): WindRandWord += WindRandA; WindRandA += 3 + hi8(word); WindRandB =
// 2 * (B + C) + A; WindRandC ^= A ^ B. Returns the new WindRandB.
u8 next_wind_random(Sim& g);

// StepRandomSeed (cs:26CF): RandomSeed = ror3(RandomSeed + 9248h). Returns the new seed.
u16 step_random_seed(Sim& g);

// ---- the frame's drawing pass (MainFrameStep order) ----------------------------------------------

// AnimateTiles (cs:3668): tile-animation phase (AnimTickCounter: every 4 ticks, 2 when SnowWind
// >= 14h; AnimRemapPtr cycles the three phase tables) and the repaint of animated tiles in view.
void animate_tiles(Sim& g);

// RedrawOverlayTiles (cs:35A1): repaint the overlay tiles (TileClassTable >= 1) of the 20x12
// window when ScrollAnimCounter is set, or the camera cell changed and GridDirtyFlag is set.
void redraw_overlay_tiles(Sim& g);

// CopyRingWindowToPage (cs:3A27): the composed play-field image from the ring, scrolled by
// FineScroll / RowRing and shifted by ShakeRows.
void copy_ring_window_to_page(Sim& g);

// UpdateEffectParticles (cs:4B8E): the 20 chain dots: plotted (XOR) inside the view, then freed.
void update_effect_particles(Sim& g);

// DrawSpriteObjects (cs:26FA): slots 115..0: visibility, drawn bit 2000h, flash 4000h consumed,
// blink countdown; SpritePassCounter +1. Records the sprites into the composing Scene image.
void draw_sprite_objects(Sim& g);

// DrawForegroundOverSprites (cs:3721): foreground tiles (TileFlagsTable 40h) around each slot
// with the drawn bit; gated by cfg.foreground_tiles and VisibleTileFlags 40h.
void draw_foreground_over_sprites(Sim& g);

// UpdateFireflies (cs:54AB): move and plot the 20 fireflies (wind, RandomSeed, flee bits).
void update_fireflies(Sim& g);

// UpdateWindAndFlakes (cs:3922): wind script step every 4th frame (ScriptPointer,
// ScriptFrameCounter, SnowWind), then move and plot the flakes while SnowWind != 0.
void update_wind_and_flakes(Sim& g);

// UpdateHud (cs:45AF): returns at once while RespawnState != 0; level award_extra_lives; then the
// lives / score / energy / BONUS fields against the HUD caches and the strip copy when dirty.
void update_hud(Sim& g);

// StepPaletteFade (cs:6772, in player.c): one step of the 16-colour DAC fade (FadeOutActive /
// FadeInActive, PaletteFadeStep) between the level palette and the dark palette; both flags
// cleared when no component moved. Writes video.dac.
void step_palette_fade(Sim& g);

// ---- tile grid edits called by the simulation -------------------------------------------------

// ScrollViewUp (cs:3363) / ScrollViewDown (cs:33AD): one step of `fine_step` scanlines:
// FineScroll, CameraRow, the ring row and the edge row load. Return the CF (true = at the limit,
// nothing moved).
bool scroll_view_up(Sim& g, u8 fine_step);
bool scroll_view_down(Sim& g, u8 fine_step);

// ScrollViewLeft (cs:3414) / ScrollViewRight (cs:3435): one tile column: CameraCol, the ring
// column and the edge column load. Return the CF (true = at the limit).
bool scroll_view_left(Sim& g);
bool scroll_view_right(Sim& g);

// The limits those primitives apply (shared with the modern camera's bounds): the camera row
// ScrollViewDown stops at (MapRows - 0Bh; the variant's rows) and the camera column
// ScrollViewRight stops at (CameraRightLimitCol, or ECh once the player is more than 20 columns
// beyond it; the variant's region maximum). ScrollViewLeft's is view.hpp camera_left_limit_col.
u16 scroll_down_limit_row(const Sim& g);
u16 scroll_right_limit_col(const Sim& g);

// RedrawTileIfVisible (cs:653D, in player.c): paint `tile` at map cell `cell` (row << 8 | col)
// into the ring when the cell is within 14h columns / 0Ch rows of the camera; then
// AnimVisibleFlag = 1. Returns the CF (true = outside, nothing drawn).
bool redraw_tile_if_visible(Sim& g, u8 tile, u16 cell);

// BlitTileToRing (cs:3B77): paint `tile` into the ring position of map cell `cell` (ring row =
// row mod 12, column = col mod 20). The caller has done the visibility test (effects cell
// changes: cell_change_apply).
void blit_tile_to_ring(Sim& g, u8 tile, u16 cell);

// ---- whole-view paints and page handling called by the runtime --------------------------------

// EnterLevelView body (cs:3AF2, between its ClearStaggeredBlocks and RevealLevelColumns calls):
// CameraCol/Row 0, ring origin 0, the 20x12 ring from the map, level update_camera_fixed_step
// until VScrollActive and HScrollDir are 0, the entry pan right (10 columns when the player is
// far right, unless LevelFlags bit 1 or the modern camera, which the fixed step has placed
// already), GridDirtyFlag 1, PrevCameraCol 55AAh, RedrawOverlayTiles,
// CopyRingWindowToPage. The runtime runs ClearStaggeredBlocks (FineScroll = 0) before it and
// RevealLevelColumns after it.
void enter_level_view(Sim& g);

// DrawStatusBarBackground (cs:454E): the HUD strip art on both images; the HUD caches are
// invalidated so update_hud redraws every field.
void draw_status_bar_background(Sim& g);

// SetLevelPalette (cs:0BA0, in system.c): DAC 0..15 = LevelPaletteBank block of CurrentLevel.
void set_level_palette(Sim& g);

// RenderTallyPanel (cs:51A3) / RenderTallyPercent (cs:5139): the exit-tally panel text and
// numbers (score; collected percentage) into the composing image.
void render_tally_panel(Sim& g);
void render_tally_percent(Sim& g);

// ClearDrawPage (cs:520C): clear the composing image (tally loops).
void clear_draw_page(Sim& g);

// FlipDisplayPage (cs:4509): swap DisplayPage / DrawPage and the composing / shown Scene image
// records; publish the shown record (game/scene.hpp). PresentFrame's flip.
void flip_display_page(Sim& g);

// SetDacBlock0To15IfFlag (system.c): colours 0..15 = `block`. The original sets them only on a
// VGA, which the reference configuration always has. (Unused: the credits screens call the
// runtime's own set_dac_block_0_15 with kStartupDacTable.)
void set_dac_block_0_to_15_if_flag(Sim& g, const std::array<tables::Rgb6, 16>& block);

// SetLevelVideoMode (cs:447D, render.c; its state effects): mode 0Dh (the BIOS default DAC: entries
// 0..63 the CGA-compatible set, 64..255 zero; display memory cleared; video output on), DisplayPage
// 0 / DrawPage 2000h (image 1 composing), both image records empty Cleared images (hud.reset(),
// no transition), DAC 0..15 = the LevelPaletteBank block of CurrentLevel. Does not publish.
void set_level_video_mode(Sim& g);

// ClearDisplayPage (cs:314A, render.c): the shown image record becomes an empty Cleared image
// (hud.reset(), no transition). Does not publish (only the credits screens use it).
void clear_display_page(Sim& g);

// ---- Scene bookkeeping (game/scene.hpp recording contract) ------------------------------------

// Identity rules (a), (b), (c): render slot `slot` (0..115) gets a new generation (handed out,
// freed, owner changed, frame word FFFFh <-> a frame).
void bump_slot_generation(Sim& g, unsigned slot);

// Identity rule (d): every render slot gets a new generation (ResetRenderSlots, LoadLevel).
void bump_all_slot_generations(Sim& g);

// A writer changed map cell `cell` (row << 8 | col). Optional: copy_ring_window_to_page compares
// the live map with the snapshot anyway; a marked row is copied without the comparison.
void note_map_cell_changed(Sim& g, u16 cell);

// A camera cut (TryCaveTrigger: CameraCut::Room). The first World image composed into each of
// the two images after it carries the strongest pending cut.
void note_camera_cut(Sim& g, CameraCut cut);

// LoadLevel finished: level_epoch + 1, a fresh map snapshot at the next image, the tile-paint
// ring invalidated, CameraCut::Level pending for both images. (The level module bumps the slot
// generations itself.)
void note_level_loaded(Sim& g);

// One MainFrameLoop iteration begins (Scene::sim_frame).
void note_main_frame(Sim& g);

// DrawLevel9Panel (cs:6C0D, objects.c), its picture: ring cells row r = 0..6, column 12 + c
// (c = 0..5) = {valid, map tile at row r, column 14h + 6 * glyph + c, class 0}. The original
// copies the tiles to the fixed ring offset 3F58h through the latches (no class, no backdrop),
// so the panel stays in the ring until a later tile draw repaints those cells.
void record_level9_panel(Sim& g, u8 glyph);

// Publish the shown image record into g.out.scene (kind Gameplay, the header fields, the DAC).
void publish_gameplay_scene(Sim& g);

// ---- transition records for the runtime's wipe loops ------------------------------------------

// RunIrisClose start, after its page copy: the shown record = a copy of the composing record
// (HUD included); both records get the Iris transition (centre, bottom row, radius E6h, no passes,
// no sprites). Publishes.
void record_iris_start(Sim& g, i16 centre_x, i16 centre_y, u16 bottom_row);

// One RunIrisClose frame, after its blackout spans and before its DrawSpriteObjects: append
// {radius, stale_row} to the composing record's passes; step = frames done (230 - radius).
// draw_sprite_objects then records into Transition::iris_sprites while the composing record's
// transition is Iris; flip_display_page publishes.
void record_iris_frame(Sim& g, u16 radius, u16 stale_row, u16 step);

// ClearStaggeredBlocks, after band step `step` (1..9): the shown record's transition becomes
// StaggeredBlocks (step = the larger of the stored and the new step when it already is one).
// Publishes.
void record_staggered_blocks_step(Sim& g, u16 step);

// RevealLevelColumns, after step `step` (1..10): the shown record = the composing record's picture
// with the shown record's HUD; transition ColumnReveal. Publishes.
void record_column_reveal_step(Sim& g, u16 step);

}  // namespace pre2
