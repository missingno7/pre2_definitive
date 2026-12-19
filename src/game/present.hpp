// Present: the drawing that is also gameplay, and the recording of the picture into the Scene.
// The sprite pass (which sprites are inside the view, blinking or flashing, and the pass counter
// the simulation reads), the tile view (the ring of painted tiles, its scrolls and edge loads, the
// overlay and animated tiles, the copy into the picture), the foreground over the sprites, the
// rope dots, the flies, the wind and the snow (they move, and draw on the random generators), the
// HUD, the exit tally's panel and the palette.
// Recon sources: c/render.c, c/sprites.c, c/level.c (HUD, particles, flies), c/player.c
// (StepPaletteFade, RedrawTileIfVisible), c/system.c (SetLevelPalette).
// Only the routines other modules or the runtime call are declared; docs/ROUTINE_MAP.md lists all.
#pragma once

#include <array>

#include "core/int.hpp"
#include "game/records.hpp"
#include "game/scene.hpp"
#include "game/tables/refs.hpp"

namespace pre2 {

struct GameState;
struct Sim;

// ---- random generators ---------------------------------------------------------------------------

// The wind generator, which most of the game's chance draws on: word += a; a += 3 + the high byte
// of word; b = 2 * (b + c) + a; c ^= a ^ b (bytes wrap). Returns the new b. Original:
// NextWindRandom.
u8 next_wind_random(Sim& g);

// The seed generator (the flies, the wanderer's moves): seed = (seed + 0x9248) rotated right by 3.
// Returns the new seed. Original: StepRandomSeed.
u16 step_random_seed(Sim& g);

// ---- the frame's drawing, in the order of the frame loop -----------------------------------------

// The animated tiles: while one is in view, every 4th frame (every 2nd once the wind reaches 20)
// they move to the next of their three phases and the animated tiles of the view are repainted.
// Original: AnimateTiles.
void animate_tiles(Sim& g);

// Repaints the tiles of the view that show a backdrop or a mask behind them, after a vertical
// scroll, or when the camera moved a tile while such tiles are in view. Original:
// RedrawOverlayTiles.
void redraw_overlay_tiles(Sim& g);

// The play field of the frame's picture: the painted tiles of the view, scrolled by the fine
// scroll and shifted down by the screen shake. Original: CopyRingWindowToPage.
void copy_ring_window_to_page(Sim& g);

// The rope dots: each steps along its angle, is drawn where it lands (XOR) and is freed: a dot
// lives for one frame. Original: UpdateEffectParticles.
void plot_rope_dots(Sim& g);

// The sprite pass: every render slot, 115 (at the back) to 0. A sprite inside the view is drawn
// and marked drawn (the gameplay reads the mark: only a drawn pickup can be taken); a flash request
// is drawn white once; a blinking sprite is drawn black except on every 4th pass. Counts the passes
// (the counter paces many gameplay timers). Original: DrawSpriteObjects.
void draw_sprite_objects(Sim& g);

// The foreground tiles drawn over the sprites around each drawn sprite, when the foreground option
// is on and the view holds foreground tiles. Original: DrawForegroundOverSprites.
void draw_foreground_over_sprites(Sim& g);

// The flies around the hero: each moves toward him (away while they flee from the water tap) and
// is drawn. Original: UpdateFireflies.
void update_flies(Sim& g);

// The wind (its script steps every 4th frame) and the snow it blows: the flakes move and are drawn
// while there is wind. Original: UpdateWindAndFlakes.
void update_wind_and_flakes(Sim& g);

// The HUD: nothing while the player is dying; extra lives are awarded first; then each field that
// changed (lives, score, hearts, BONUS letters) is redrawn. Original: UpdateHud.
void update_hud(Sim& g);

// One step of the fade between the level palette and the dark palette (colours 0..15), in either
// direction; the fade ends at the first step where no colour moved. Original: StepPaletteFade.
void step_palette_fade(Sim& g);

// ---- the tile view, moved by the camera ----------------------------------------------------------

// The view moves up or down by `fine_step` pixel lines; crossing a tile row moves the camera a row
// and paints the row that comes into view. False when the view is already at the top or the
// bottom limit (nothing moved). Original: ScrollViewUp / ScrollViewDown.
bool scroll_view_up(Sim& g, u8 fine_step);
bool scroll_view_down(Sim& g, u8 fine_step);

// The camera moves one tile column left or right and paints the column that comes into view.
// False at the limit (nothing moved). Original: ScrollViewLeft / ScrollViewRight.
bool scroll_view_left(Sim& g);
bool scroll_view_right(Sim& g);

// The limits of those scrolls (the modern camera's bounds as well): the lowest camera row (the
// map's rows less the 11 the view shows; the widescreen simulation's own) and the rightmost camera
// column (the level's limit, or the map's last view once the player is more than 20 columns beyond
// it; the widescreen simulation's region). The left limit is view.hpp camera_left_limit_col.
u16 scroll_down_limit_row(const Sim& g);
u16 scroll_right_limit_col(const Sim& g);

// Paints `tile` at map cell `cell` (row * 256 + column) when the cell is in the view. True when it
// did. Original: RedrawTileIfVisible.
bool redraw_tile_if_visible(Sim& g, u8 tile, u16 cell);

// Paints `tile` into the view's ring at map cell `cell` (ring row = row mod 12, column = column
// mod 20). The caller knows the cell is in view. Original: BlitTileToRing.
void blit_tile_to_ring(Sim& g, u8 tile, u16 cell);

// ---- whole-view paints and the picture pages, called by the runtime ------------------------------

// A level's view is set up: the camera at the map's top-left and the view painted, then the camera
// placed on the player as the follow camera would place it, then (unless the level says not to or
// the modern camera is on) a pan right of half a view when the player stands in the right half;
// the first picture. The runtime clears the screen before it (fine scroll 0) and reveals the
// picture after it. Original: EnterLevelView.
void enter_level_view(Sim& g);

// The HUD strip's background on both pictures; every field is redrawn by the next update_hud.
// Original: DrawStatusBarBackground.
void draw_status_bar_background(Sim& g);

// Colours 0..15 become the current level's palette. Original: SetLevelPalette.
void set_level_palette(Sim& g);

// The exit tally's panel: "SCORE" and the score, then "LEVEL COMPLETED" and the percentage of the
// level's secrets and items found. Original: RenderTallyPanel / RenderTallyPercent.
void render_tally_panel(Sim& g);
void render_tally_percent(Sim& g);

// The picture being composed is cleared (the tally's frames). Original: ClearDrawPage.
void clear_draw_page(Sim& g);

// The composed picture is shown and the shown one becomes the next to compose (two pictures in
// turn); the shown one is published (game/scene.hpp). Original: FlipDisplayPage.
void flip_display_page(Sim& g);

// Colours 0..15 from a 16-colour table, at once: the screens' palettes and the startup palette.
// Original: SetDacBlock0To15IfFlag (made on a VGA only; the reference machine has one).
void set_dac_block_0_15(Sim& g, const std::array<tables::Rgb6, 16>& block);

// The level's video mode: the BIOS's default palette (colours 0..63 the CGA-compatible set, the
// rest black), both pictures empty and cleared (no HUD, no transition), the picture unblanked and
// unpanned, the second picture composing; then the level palette. Does not publish. Original:
// SetLevelVideoMode.
void set_level_video_mode(Sim& g);

// The shown picture becomes empty and cleared (no HUD, no transition). Does not publish (only the
// credits screens use it). Original: ClearDisplayPage.
void clear_display_page(Sim& g);

// ---- Scene bookkeeping (game/scene.hpp recording contract) ------------------------------------

// Render-slot identity (scene.hpp "Identity of sprites"). Every write that frees or fills a
// render slot goes through one of the four writers below; the other frame-word writes (a new
// animation frame, the mirror, the flash, the drawn bit) keep the slot's identity. Outside them
// only the allocators (which hand out a free record and leave the frame to their caller), the
// reset helpers (followed by bump_all_slot_generations) and a few named places that settle the
// identity themselves call bump_slot_generation.

// Identity rules (a), (b), (c): render slot `slot` (0..626) gets a new generation (handed out,
// freed, owner changed, frame word 0xFFFF <-> a frame). Slot 0 follows rule (e) instead.
void bump_slot_generation(Sim& g, unsigned slot);

// Writes the frame word of render slot `slot`: a write that frees a live slot or fills a free
// one bumps its generation (rules (a), (b)). The frame word's other changes keep the identity.
void set_slot_frame(Sim& g, unsigned slot, u16 frame);

// Frees render slot `slot`; its generation moves when it held a sprite (rule (b)).
inline void free_render_slot(Sim& g, unsigned slot) { set_slot_frame(g, slot, kSlotFree); }

// An allocator's record: render slot `slot` shows `frame` with a new identity (rule (a)),
// whatever the slot held before (the dust ring overwrites its oldest puff, live or not).
void hand_out_render_slot(Sim& g, unsigned slot, u16 frame);

// A slot rebuilt every frame from a record outside the slots (the effect draw list from the
// pickups, the terrain slots from the platforms) shows `frame`: a new identity when an empty
// slot starts to show something, or when the record behind it changed (`new_owner`; rules (a),
// (c)). A live slot that a source turns free keeps its generation (only a source's 0xFFFF frame
// word could, and no shown pickup or platform has one).
void show_in_render_slot(Sim& g, unsigned slot, u16 frame, bool new_owner);

// Debug builds (NDEBUG off) only: every render slot whose occupancy changed since the last call
// has a new generation. Called by the sprite pass; nothing in a release build.
void check_slot_identities(GameState& s);

// Identity rule (d): every render slot gets a new generation (a level load, a slot reset).
void bump_all_slot_generations(Sim& g);

// A writer changed map cell `cell` (row * 256 + column). Optional: copy_ring_window_to_page
// compares the live map with the snapshot anyway; a marked row is copied without the comparison.
void note_map_cell_changed(Sim& g, u16 cell);

// A camera cut (a cave passage: CameraCut::Room). The first World image composed into each of
// the two pictures after it carries the strongest pending cut.
void note_camera_cut(Sim& g, CameraCut cut);

// A level was loaded: level_epoch + 1, a fresh map snapshot at the next image, the tile-paint
// ring invalidated, CameraCut::Level pending for both pictures. (The level module bumps the slot
// generations itself.)
void note_level_loaded(Sim& g);

// A frame of the main loop begins (Scene::sim_frame).
void note_main_frame(Sim& g);

// The minotaur's panel (level 9), its picture: ring rows r = 0..6, columns 12 + c (c = 0..5)
// show the map's tile at row r, column 20 + 6 * glyph + c (no backdrop). The original copies the
// tiles straight into the view's ring, so the panel stays until a later tile paint covers those
// cells. Original: DrawLevel9Panel.
void record_level9_panel(Sim& g, u8 glyph);

// Publish the shown picture into g.out.scene (kind Gameplay, the header fields, the palette).
void publish_gameplay_scene(Sim& g);

// ---- transition records for the runtime's wipe loops ------------------------------------------

// The iris closing on the hero, its start (after the picture is copied): the shown record is a copy
// of the composing record (HUD included); both records get the Iris transition (centre, bottom row,
// radius E6h, no passes, no sprites). Publishes. Original: RunIrisClose.
void record_iris_start(Sim& g, i16 centre_x, i16 centre_y, u16 bottom_row);

// One frame of the closing iris, after its black spans and before its sprite pass: appends
// {radius, stale_row} to the composing record's passes; step = frames done (230 - radius).
// draw_sprite_objects then records into Transition::iris_sprites while the composing record's
// transition is Iris; flip_display_page publishes.
void record_iris_frame(Sim& g, u16 radius, u16 stale_row, u16 step);

// The screen clearing in staggered blocks, after band step `step` (1..9): the shown record's
// transition becomes StaggeredBlocks (step = the larger of the stored and the new step when it
// already is one). Publishes. Original: ClearStaggeredBlocks.
void record_staggered_blocks_step(Sim& g, u16 step);

// The level's picture revealed column by column, after step `step` (1..10): the shown record =
// the composing record's picture with the shown record's HUD; transition ColumnReveal. Publishes.
// Original: RevealLevelColumns.
void record_column_reveal_step(Sim& g, u16 step);

}  // namespace pre2
