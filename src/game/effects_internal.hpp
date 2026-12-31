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

// Sprite frames (frame numbers, without the frame word's flag bits).
// Bones (kBonesFrame, effects.hpp): what a killed creature or the player's lost energy bursts
// into. Frames 46h..49h spin while they slide; touched, each one is small food (types 11h..14h):
// a piece of energy back.
inline constexpr u16 kBonesLastFrame = 0x49;
inline constexpr u16 kFirstPickupFrame = 0x80;    // pickup sprites 80h.. (the random ones: 80h..DEh)
inline constexpr u16 kRandomPickupFrames = 0x5F;
inline constexpr u16 kFirstScoreFrame = 0x4A;     // score popups 4Ah..5Ah: BonusPointTable values
inline constexpr u16 kLastScoreFrame = 0x5A;
inline constexpr u16 kExtraLifePopupFrame = 0xE3;

// Rubble of a breakable secret wall, by its sprite: a grey stone chip (levels 6 and 7), a brown
// one (level 3), a yellow star (the other levels), a red star (level 8's last hit throws them at
// the attacker). The pieces fall through the scenery, live at most 50 frames and cannot be taken.
inline constexpr u16 kGreyChipFrame = 0x12C;
inline constexpr u16 kBrownChipFrame = 0x132;
inline constexpr u16 kYellowStarFrame = 0x134;
inline constexpr u16 kRedStarFrame = 0x136;
inline constexpr bool is_rubble_frame(u16 frame_number) {
    return frame_number == kGreyChipFrame || frame_number == kBrownChipFrame || frame_number == kYellowStarFrame ||
           frame_number == kRedStarFrame;
}

// The word EXTRA! (the score popups' word sprite, between YUCK!! E4h and SUPER! E6h). A wall's
// last hit (but on level 8) throws four of them at the attacker with the stars; like the rubble
// they fall through the scenery and cannot be taken.
inline constexpr u16 kExtraSignFrame = 0xE5;

inline constexpr bool can_be_taken(u16 frame) {
    return frame != kExtraSignFrame && !is_rubble_frame(frame);
}

// A particle accepts the player's touch only once its life is at most BCh: ten frames after its
// spawn (the burst starts at C6h).
inline constexpr u16 kParticleLife = 0xC6;
inline constexpr i16 kParticleTouchableLife = 0xBC;

// ---- render slots ----------------------------------------------------------------------------

// The sound source of a render slot: its position. The widescreen simulation's extension slots
// above FEh are reported as FFh (the slot byte is only an observation; the mixer uses the
// position).
inline AudioSource slot_sound_source(const SlotHeader& h, unsigned slot) {
    return AudioSource{AudioSourceKind::Record, false, h.x, h.y,
                       static_cast<u8>(slot < 0xFF ? slot : 0xFF)};
}

// The level's pickup behind a draw-list record is collected for the rest of the level (a
// particle's link is kNone: nothing).
inline void retire_pickup(GameState& s, PickupRef link) {
    if (link.index != PickupRef::kNone) s.live.pickups[link.index].frame = assets::kPickupUnused;
}

// ---- bursts (effects_pools.cpp) --------------------------------------------------------------

// RandomDebrisFrame: a random pickup sprite for a burst (frames 80h..DEh, drawn bit set).
u16 random_pickup_frame(Sim& g);

// SpawnPlayerBurst: `hearts` hearts and the loose pieces fly off as bones (six per heart, one per
// piece) from kBonesAbovePlayer above the player's feet, to be collected again; the pieces become
// 0. True when bones flew; false (pieces kept) when the count's low byte is 0, which is also the
// case for a count of 256 (see the definition). What happens to the hearts is the caller's: the
// skull takes them all, a hazard one.
bool scatter_player_energy(Sim& g, u8 hearts);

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
