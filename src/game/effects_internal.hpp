// Private declarations of the effects module (effects*.cpp): the routines of recon c/effects.c and
// c/player.c that only the effects files call (docs/ROUTINE_MAP.md "private to effects.hpp" rows).
// Render slots are named by their slot number (0..115, and 116.. in the widescreen simulation);
// creatures by their index c in the creature pool (0..11 = render slots 11..22); secret cells by
// their index in live.cell_changes.
#pragma once

#include "assets/level_records.hpp"
#include "core/int.hpp"
#include "game/output.hpp"
#include "game/pools.hpp"
#include "game/present.hpp"
#include "game/records.hpp"
#include "game/sim.hpp"

namespace pre2 {

namespace effects_detail {

// ---- vocabulary ------------------------------------------------------------------------------

// Sound effects started by the effects (audio.md 5 lists every trigger).
namespace sfx {
inline constexpr u16 kBomb = 0;            // the bomb and transmute pickups
inline constexpr u16 kHurt = 1;            // a hazard or an energy-scatter pickup hurts the player
inline constexpr u16 kKill = 2;            // a weapon kills a creature
inline constexpr u16 kBounce = 3;          // the player bounces on a creature
inline constexpr u16 kBonus = 4;           // extra life, energy, a bouncing big bonus
inline constexpr u16 kPickup = 8;          // most pickups
inline constexpr u16 kCreatureHurts = 9;   // a creature hurts the player
}  // namespace sfx

// Sprite frames (frame numbers, without the frame word's flag bits).
// Bones: what a killed creature or the player's lost energy bursts into. Frames 46h..49h spin
// while they slide; touched, each one is small food (types 11h..14h): a piece of energy back.
inline constexpr u16 kBonesFrame = 0x46;
inline constexpr u16 kBonesLastFrame = 0x49;
inline constexpr u16 kFirstPickupFrame = 0x80;    // pickup sprites 80h.. (the random ones: 80h..DEh)
inline constexpr u16 kRandomPickupFrames = 0x5F;
inline constexpr u16 kFirstScoreFrame = 0x4A;     // score popups 4Ah..5Ah: BonusPointTable values
inline constexpr u16 kLastScoreFrame = 0x5A;
inline constexpr u16 kExtraLifePopupFrame = 0xE3;

// Rubble of a broken secret wall: these pieces fall through the scenery and live at most 50
// frames. The last hit of a wall also throws pieces of frame E5h, which fall through as well.
inline constexpr u16 kWallPieceFrame = 0xE5;
inline constexpr bool is_rubble_frame(u16 frame_number) {
    return frame_number == 0x12C || frame_number == 0x132 || frame_number == 0x134 || frame_number == 0x136;
}

// A particle accepts the player's touch only once its life is at most BCh: ten frames after its
// spawn (the burst starts at C6h).
inline constexpr u16 kParticleLife = 0xC6;
inline constexpr i16 kParticleTouchableLife = 0xBC;

// A speed in 1/16 pixel per frame (negative: left or up) as the 16-bit word the burst
// parameters take.
inline constexpr u16 speed_word(int speed) { return static_cast<u16>(speed); }

// The whole pixels a speed moves in a frame: the speed (1/16 pixel per frame, read as signed)
// shifted arithmetically, so a slow leftward speed still moves one pixel left.
inline constexpr i16 pixel_step(i16 speed) { return speed >> 4; }

// The tile (16 pixels) a position in pixels lies in; the position is read as signed, so a point
// left of or above the map has a negative tile.
inline constexpr i16 tile_of(i16 pixel) { return pixel >> 4; }

// The map cell (row * 256 + column) of a pixel position. Row and column are taken modulo 256, as
// the original assembles the cell from two bytes: a point left of or above the map wraps into
// the map's other edge.
inline constexpr u16 cell_at(i16 x, i16 y) {
    return static_cast<u16>((tile_of(y) & 0xFF) << 8 | (tile_of(x) & 0xFF));
}

// ---- render slots ----------------------------------------------------------------------------

// Creature c (pools.hpp child_at: 0..11 the original slots, 12.. the widescreen simulation's).
inline unsigned child_render_slot(unsigned c) { return child_slot_number(c); }

// The spawner (level entity) that creature c belongs to.
inline assets::Entity& spawner_of(Sim& g, unsigned c) {
    return g.st.live.entities.records[child_at(g.st, c).owner.index];
}

// The sound source of a render slot: its position. The widescreen simulation's extension slots
// above FEh are reported as FFh (the slot byte is only an observation; the mixer uses the
// position).
inline AudioSource slot_sound_source(const SlotHeader& h, unsigned slot) {
    return AudioSource{AudioSourceKind::Record, false, static_cast<i16>(h.x), static_cast<i16>(h.y),
                       static_cast<u8>(slot < 0xFF ? slot : 0xFF)};
}

// The level's pickup behind a draw-list record is collected for the rest of the level (a
// particle's link is kNone: nothing).
inline void retire_pickup(GameState& s, SourceRef link) {
    if (link.index != SourceRef::kNone) s.live.effect_sources[link.index].frame = assets::kEffectSourceUnused;
}

// Frees render slot `slot`; its generation moves when it held a sprite (scene identity rule (b)).
inline void free_render_slot(Sim& g, unsigned slot) {
    SlotHeader& h = g.st.slots.header(slot);
    const bool was_live = h.frame != kSlotFree;
    h.frame = kSlotFree;
    if (was_live) bump_slot_generation(g, slot);
}

// ---- bursts (effects_pools.cpp) --------------------------------------------------------------

// RandomDebrisFrame: a random pickup sprite for a burst (frames 80h..DEh, drawn bit set).
u16 random_pickup_frame(Sim& g);

// SpawnPlayerBurst: the player's energy flies off as bones (six per heart plus the loose pieces)
// from 48 pixels above the player's feet, to be collected again; the energy becomes 0. Nothing
// without energy.
void scatter_player_energy(Sim& g);

// ---- weapon hits (effects_hits.cpp) ----------------------------------------------------------

// ApplyFollowerHitToObjects: the weapon in render slot `weapon_slot` (the club, slot 0, or a
// thrown weapon, slots 2..5) against the creatures. True when it hit one (the weapon is spent).
bool hit_creature_with_weapon(Sim& g, unsigned weapon_slot);

// DestroyObjectWithDebris: creature c dies, killed by the sprite in render slot `killer_slot`
// (whose facing sets the direction of a knockback).
void kill_creature(Sim& g, unsigned c, unsigned killer_slot);

// ---- secret cells (effects_cells.cpp) --------------------------------------------------------

// TriggerCellChangeGroup: the weapon in render slot `weapon_slot` against the secret cells. True
// when a secret was revealed (with every secret cell connected to it).
bool hit_secret_cells(Sim& g, unsigned weapon_slot);

}  // namespace effects_detail
}  // namespace pre2
