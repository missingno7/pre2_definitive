// Level: the simulation parts of c/level.c (level load and resets, caves and rising blocks,
// platforms, camera chain and shake, the dust, extra lives and collection rewards) and the
// level-load parts of c/render.c (LoadLevel, tile classes, animated-tile tables, secret cells,
// sprite rebasing, the pristine bank, the level-code digits).
// level.md is not a spec file: see level-format.md, level-progression.md, triggers.md, camera.md.
// Only the routines other modules or the runtime call are declared; docs/ROUTINE_MAP.md lists all.
#pragma once

#include <cstddef>

#include "core/int.hpp"

namespace pre2 {

namespace assets {
struct IndexedImage;
struct LevelFile;
}
struct Sim;
struct LevelState;

// ---- level load and resets ---------------------------------------------------------------------

// LoadLevel: the state effects of loading level `level` (all files are preloaded:
// g.level_assets(level)). CurrentLevel = level, level.loaded_level = level; collect totals (above
// level 0Ah halved, else cleared); the level's state block (level.tables, live) and its template
// copy; the 64K map exactly as the original's copy-back leaves its level segment (content beyond
// MapRows is level data, then the backdrop, not zero); MapRows; tile classes, animated-tile
// tables, secret cells, sprite rebasing, the level-code digits (effects compute_password_code),
// the pristine bank of the rising blocks, CheckpointX/Y = LevelStartX/Y, the wind script at its
// start (life.wind: ScriptPointer, ScriptFrameCounter).
void load_level(Sim& g, u8 level);

// The map's memory (level.map: 64 KiB, the original's level segment) as LoadLevel's copy-back
// leaves it, before the backdrop: the map, then past its last row the level's data that cell
// reads below the map can see (TileIndexTable, the file graphics in the planar layout, the state
// block), then 0.
void fill_map_memory(LevelState& level, const assets::LevelFile& file);

// LoadSqzFile of a 320x200 planar picture (BACKn, GAMEOVER) into the map's memory at `offset`
// (the original's level segment): its 32000 bytes (plane 0..3, 8000 each, 40-byte rows, bit 7
// leftmost) overwrite level.map there (bytes past the 64K are lost).
void decode_picture_into_map_memory(Sim& g, const assets::IndexedImage& picture, std::size_t offset);

// ResetLevelState: game-state.md 2 in order: reset_life_block, restore_level_block,
// SubAnimKey 0, PrevCameraCol 0x55AA (present state), PopupRingHead = dust slot 0, reset_render_slots,
// SetLevelPalette (present set_level_palette), FlakeTable (512 NextWindRandom draws),
// reset_flies, the rising blocks back in place, free_chain_dots, free_l5_projectiles,
// the hearts full (Energy = PlayerHealth::kFullHearts), Level9ScriptPtr = kLevel9NotStarted, the
// wind script at its start (life.wind). ShakeRows is reset with the per-life block (game-state.md 4.2).
void reset_level_state(Sim& g);

// ResetRenderSlots: the data reset of state.hpp reset_render_slots plus the generation bump of
// every render slot (game/scene.hpp identity rule (d)).
void reset_render_slots(Sim& g);

// ---- per-frame updates (MainFrameStep order) ---------------------------------------------------

// The five dust puffs (render slots 6..10, frames 35h..39h), newest first: each rises one pixel
// and shows its next frame; past 39h it is gone. Original: UpdatePopupRing.
void update_dust(Sim& g);

// UpdateTerrainEntities: the 16 platforms (falling / moving, the player landing on them) and their
// render slots 91.. (the rest freed; overflow into 98.. per STATE_MAP).
void update_platforms(Sim& g);

// UpdateProximityTriggers: rising blocks; a block fires when the player's cell comes within 8 of
// its trigger cell (ShakeMagnitude 7); a fired block rises one row every 4th frame, the row it
// leaves filled from the pristine bank (cfg.trap_fill_bugfix applies here), and visible cells are
// redrawn (present redraw_tile_if_visible).
void update_proximity_triggers(Sim& g);

// UpdateCameraFollow: CameraFixedStep 0, then UpdateCameraScroll (table-driven vertical steps,
// horizontal follow; scrolls through present scroll_view_*).
void update_camera_follow(Sim& g);

// UpdateCameraFixedStep: UpdateCameraScroll with CameraFixedStep 1 (vertical steps 10h, no
// forced down-scroll). Called by present enter_level_view until the pan is done.
//
// With the modern camera (view.hpp ModernCamera; project's own rule) UpdateCameraScroll keeps its
// head (nothing while ScrollFollowGate is set) and moves the camera towards the controller's
// position (game/follow_camera.hpp) through the scroll primitives: X unless LevelFlags bit 1, Y
// unless bit 2 (the forced scroll keeps UpdateVerticalCamera). The fixed step seeds it.
void update_camera_fixed_step(Sim& g);

// The modern camera placed for a free cave arrival (TryCaveTrigger with a zero follow gate, at
// the end of its pan): the controller seeded on its axes. Nothing with the original camera.
void seed_modern_camera(Sim& g);

// The idle look-around (Original: the look branch of UpdatePlayerStateIdle) with the modern
// camera: asked of its controller in the direction faced (project's own rule). False, and
// nothing done, with the original camera, whose look scrolls the view itself.
bool look_with_modern_camera(Sim& g, bool facing_left);

// UpdateCameraShake: ShakeMagnitude 0 idle, 1 clears ShakeRows, >= 2: on odd SpritePassCounter
// PlayerY -3 (unless CurrentAnimId 5 or 20h) and magnitude +1; ShakeRows.
void update_camera_shake(Sim& g);

// ApplyCollectionRewards (in player.c): all five BONUS letters drop the fridge above the player
// and start BonusFlashTimer; else the three utensils (SpecialItemMask 38h) are used up and the
// creatures transformed (EnemyTransformTimer).
void apply_collection_rewards(Sim& g);

// UpdateHud head (in level.c): the extra life every 25000 points. Called by present update_hud
// after its RespawnState gate. Blocks = Score / 25000; for each new block increment_player_lives,
// then one popup E3h at the player (effects spawn_score_popup). A quotient above 0xFFFF
// (score >= 1638400000) is the original's divide fault: trap.
void award_extra_lives(Sim& g);

// IncrementPlayerLives (in player.c): Lives +1 unless 99. Lives above 99 (never reached: nothing
// else raises Lives) would make the original crash itself (an anti-trainer trap).
void increment_player_lives(Sim& g);

// ---- TryCaveTrigger, split at its two waits ------------------------------------------------------
//
//   if (auto hit = try_cave_trigger_begin(g); hit.found) {
//       // ClearStaggeredBlocks: FineScroll = 0, the staggered wipe of the shown image.
//       try_cave_trigger_finish(g, hit.index);
//       // RevealLevelColumns: the column reveal of the composed view.
//   }

struct CaveTriggerHit {
    bool found = false;
    u8 index = 0;   // live.cave_triggers record
};

// Head: nothing unless the player has just crouched (LandingBlockTimer), has no glider and
// stands on a cave's entry cell; on a hit: the scene cut, PlayerVelX/VelY = 0.
CaveTriggerHit try_cave_trigger_begin(Sim& g);

// Body after ClearStaggeredBlocks, up to the RevealLevelColumns call: the right scroll limit
// lifted during the pan, the player to the destination cell, the camera pan rows then columns
// (present scroll_view_*), ScrollFollowGate = record gate, LandingBlockTimer 0, the level-5 tree
// reset (LevelFlags &= 1, Level5* values, the low byte of Level5Phase = 0,
// level5_fill_terrain_slots), then one frame: RedrawOverlayTiles, CopyRingWindowToPage,
// UpdateTerrainEntities, BuildEffectDrawList, UpdateObjects, DrawSpriteObjects; then
// try_cave_trigger_finish_tail: DrawForegroundOverSprites, UpdateFireflies, UpdateWindAndFlakes
// (split at the sprite pass, the nested-frame point).
void try_cave_trigger_finish(Sim& g, u8 index);
void try_cave_trigger_finish_tail(Sim& g);

}  // namespace pre2
