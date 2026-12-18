// Private declarations of the boss module (boss.cpp: the gorilla; boss_pose.cpp: its skeleton;
// boss_level5.cpp: the tree; boss_level9.cpp: the minotaur). Not for other modules.
#pragma once

#include "core/int.hpp"
#include "game/present.hpp"

namespace pre2 {

struct Sim;

namespace boss_detail {

// Player reactions shared by the three bosses.
inline constexpr u8 kHurtFrames = 44;           // the player's hurt (blink) countdown after a hit
inline constexpr u8 kKnockbackTraction = 3;     // MotionShift: a knocked-back player slides
inline constexpr i16 kBounceVelY = -64;         // landing on a boss's bounce pad
inline constexpr i16 kHighBounceVelY = -128;    // the same with up held

// Sound effects the bosses start (the effect table of SAMPLE.SQZ).
inline constexpr u16 kSoundPlayerHurt = 1;
inline constexpr u16 kSoundMinotaur = 2;        // the minotaur script's sound opcode
inline constexpr u16 kSoundHighBounce = 3;
inline constexpr u16 kSoundBossHit = 8;

// Screen shakes (ShakeMagnitude).
inline constexpr u8 kLandingShake = 7;          // the gorilla lands
inline constexpr u8 kStompShake = 4;            // the gorilla pounds, the tree stamps

// The gorilla's animation script bytes (tables::kBossAnimScripts).
inline constexpr u8 kAnimJump = 0x80;      // set: a signed jump of the cursor, else an op
inline constexpr u8 kLoweredPose = 0x40;   // in an op: the pose 1..2 px lower (boss_pose.cpp)

// Frame word write of render slot `slot` with the scene identity rules: a write that turns a
// free slot into a frame, or a frame into a free slot, bumps the slot generation.
void set_slot_frame(Sim& g, unsigned slot, u16 frame);

// Hurts the player and throws him back: the hurt countdown, the attack animation released, the
// velocities (1/16 px per frame) and the slippery traction that lets him slide.
void knock_back_player(Sim& g, i16 vel_x, i16 vel_y);

// The boss's energy bar (Original: SetGaugeSprites): `count` sprites (at most 8) in the gauge
// slots 108..115, the rest free. A bar of at least one sprite first switches to the boss music.
void set_gauge_sprites(Sim& g, unsigned count);

// The gorilla's pose for animation op `op` (Original: PlaceBossParts): its five parts placed
// from the anchor and drawn in slots 103..107; the slots of the head, the guard arm and the
// strike arm are remembered for the hit tests.
void place_boss_parts(Sim& g, u8 op);

// A boss's defeat (the gorilla's and the tree's): four fans of random pickups around the point
// O = (origin_x, origin_y), at O, O + (32, 32), O + (-32, 32) and O + (-64, -32), then the lighter
// that opens the level's exit, at the last of those points.
void spawn_defeat_pickups(Sim& g, i16 origin_x, i16 origin_y);

}  // namespace boss_detail
}  // namespace pre2
