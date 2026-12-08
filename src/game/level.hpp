// Level: the simulation parts of c/level.c (level load and resets, cave and proximity triggers,
// terrain entities, camera chain and shake, trail ring, extra lives and collection rewards) and
// the level-load parts of c/render.c (LoadLevel, tile classes, animated-tile tables, secret tile
// patches, entity sprite rebase, pristine bank, decor list).
// level.md is not a spec file: see level-format.md, level-progression.md, triggers.md, camera.md.
// Only the routines other modules or the runtime call are declared; docs/ROUTINE_MAP.md lists all.
#pragma once

#include <cstddef>

#include "core/int.hpp"

namespace pre2 {

namespace assets {
struct IndexedImage;
}
struct Sim;

// ---- level load and resets ---------------------------------------------------------------------

// LoadLevel (cs:3ED6): the state effects of loading level `level` (all files are preloaded:
// g.level_assets(level)). CurrentLevel = level, level.loaded_level = level; collect totals (above
// level 0Ah halved, else cleared); the state block 7E5Eh..9202h (level.tables, live) and its
// template copy; the 64K map exactly as the original's copy-back leaves LevelSegment (the four
// stash planes written in sequence from offset 0, wrapping: content beyond MapRows is level
// data, not zero); MapRows; tile classes, animated-tile tables, secret tile patches, entity
// sprite rebase, effect-source scroll, pristine bank, decor list (BuildDecorList also calls
// effects compute_password_code), CheckpointX/Y = LevelStartX/Y, ScriptPointer and
// ScriptFrameCounter. The slot fill with the caller's AH (00FFh words) is overwritten by
// ResetRenderSlots before any read (dead store, STATE_MAP open questions).
void load_level(Sim& g, u8 level);

// LoadSqzFile of a 320x200 planar picture (BACKn, GAMEOVER) into LevelSegment + `offset`: its
// 32000 bytes (plane 0..3, 8000 each, 40-byte rows, bit 7 leftmost) overwrite level.map there
// (bytes past 10000h are outside the segment).
void decode_picture_into_level_segment(Sim& g, const assets::IndexedImage& picture, std::size_t offset);

// ResetLevelState (cs:5237): game-state.md 2 in order: reset_life_block, restore_level_block,
// SubAnimKey 0, PrevCameraCol 55AAh (present state), PopupRingHead = trail 0, reset_render_slots,
// SetLevelPalette (present set_level_palette), FlakeTable (512 NextWindRandom draws),
// reset_fireflies, RestoreSceneryMap, free_chain_dots, free_l5_projectiles, Energy 3,
// Level9ScriptPtr = kLevel9NotStarted, ScriptPointer = kLevelWindScript[CurrentLevel],
// ScriptFrameCounter 0. ShakeRows is reset with the per-life block (game-state.md 4.2).
void reset_level_state(Sim& g);

// ResetRenderSlots (cs:55FC): the data reset of state.hpp reset_render_slots plus the
// generation bump of every render slot (game/scene.hpp identity rule (d)).
void reset_render_slots(Sim& g);

// ---- per-frame updates (MainFrameStep order) ---------------------------------------------------

// UpdatePopupRing (cs:581E): the five trail slots backwards from PopupRingHead: frame & 1FFFh
// (also on free slots: quirk), +1, Y -1, freed at frame 3Ah.
void update_popup_ring(Sim& g);

// UpdateTerrainEntities (cs:4907): the 16 terrain records (falling / directional motion, riding)
// and their render slots 91.. (+ FFFFh terminator; overflow into 98.. per STATE_MAP).
void update_terrain_entities(Sim& g);

// UpdateProximityTriggers (cs:53F6): fire within 8 of the player tile (ShakeMagnitude 7); a
// fired trigger copies one reveal step every 4th frame from the pristine bank into the map
// (cfg.trap_fill_bugfix applies here) and redraws visible cells (present redraw_tile_if_visible).
void update_proximity_triggers(Sim& g);

// UpdateCameraFollow (cs:5643): CameraFixedStep 0, then UpdateCameraScroll (table-driven
// vertical steps, horizontal follow; scrolls through present scroll_view_*).
void update_camera_follow(Sim& g);

// UpdateCameraFixedStep (cs:5634): UpdateCameraScroll with CameraFixedStep 1 (vertical steps
// 10h, no forced down-scroll). Called by present enter_level_view until the pan is done.
//
// With the modern camera (view.hpp ModernCamera; project's own rule) UpdateCameraScroll keeps its
// head (nothing while ScrollFollowGate is set) and moves the camera towards the controller's
// position (game/follow_camera.hpp) through the scroll primitives: X unless LevelFlags bit 1, Y
// unless bit 2 (the forced scroll keeps UpdateVerticalCamera). The fixed step seeds it.
void update_camera_fixed_step(Sim& g);

// The modern camera placed for a free cave arrival (TryCaveTrigger with a zero follow gate, at
// the end of its pan): the controller seeded on its axes. Nothing with the original camera.
void seed_modern_camera(Sim& g);

// UpdateCameraShake (cs:4C30): ShakeMagnitude 0 idle, 1 clears ShakeRows, >= 2: on odd
// SpritePassCounter PlayerY -3 (unless CurrentAnimId 5 or 20h) and magnitude +1; ShakeRows.
void update_camera_shake(Sim& g);

// ApplyCollectionRewards (cs:67D7, in player.c): BonusLetterMask 1Fh: bonus burst at the player
// and BonusFlashTimer; else SpecialItemMask &= ~38h with EnemyTransformTimer.
void apply_collection_rewards(Sim& g);

// UpdateHud head (cs:45AF..45DF, in level.c): the 25000-point extra-life rule. Called by present
// update_hud after its RespawnState gate. Blocks = Score / 25000; for each new block
// increment_player_lives, then one pop-up E3h at the player (effects spawn_debris_element).
// A quotient above FFFFh (score >= 1638400000) is the original's divide fault: trap.
void award_extra_lives(Sim& g);

// IncrementPlayerLives (cs:65D6, in player.c): Lives +1 unless 63h. Lives above 63h (never
// reached: nothing else raises Lives) would patch DrawSpriteObjects to IRET.
void increment_player_lives(Sim& g);

// ---- TryCaveTrigger (cs:52FE), split at its two waits -------------------------------------------
//
//   if (auto hit = try_cave_trigger_begin(g); hit.found) {
//       // ClearStaggeredBlocks (cs:30C6): FineScroll = 0, the staggered wipe of the shown image.
//       try_cave_trigger_finish(g, hit.index);
//       // RevealLevelColumns (cs:3054): the column reveal of the composed view.
//   }

struct CaveTriggerHit {
    bool found = false;
    u8 index = 0;   // live.cave_triggers record
};

// Head: returns nothing when LandingBlockTimer is 0 or PlayerAltModeFlag is set or no record's
// source tile equals the player tile (GetPlayerTile); on a hit: the scene cut, PlayerVelX/VelY = 0.
CaveTriggerHit try_cave_trigger_begin(Sim& g);

// Body after ClearStaggeredBlocks (level.c after the ClearStaggeredBlocks call, up to the
// RevealLevelColumns call): CameraRightLimitCol EC during the pan, player to the destination
// cell, camera pan rows then columns (present scroll_view_*), ScrollFollowGate = record gate,
// LandingBlockTimer 0, the level-5 setup (LevelFlags &= 1, Level5* values, the low byte of
// Level5Phase = 0, level5_fill_terrain_slots), then one frame: RedrawOverlayTiles,
// CopyRingWindowToPage, UpdateTerrainEntities, BuildEffectDrawList, UpdateObjects,
// DrawSpriteObjects; then try_cave_trigger_finish_tail: DrawForegroundOverSprites,
// UpdateFireflies, UpdateWindAndFlakes (split at the sprite pass, the nested-frame point).
void try_cave_trigger_finish(Sim& g, u8 index);
void try_cave_trigger_finish_tail(Sim& g);

}  // namespace pre2
