// Effects: what the player touches (creatures, pickups, hazards, exits, checkpoints), weapon hits
// on creatures and secret cells, bursts and score popups, the pickups on screen, the level code
// (recon c/effects.c without the boss pose routines, and TickDebrisSlots / UpdateBurstParticles of
// c/player.c; items-and-scoring.md, effects.md, triggers.md 4, passwords.md).
// Only the routines other modules or the runtime call are declared; docs/ROUTINE_MAP.md lists all.
#pragma once

#include "core/int.hpp"

namespace pre2 {

struct Sim;

// UpdateFollowerSlots: each thrown weapon (slots 2..5), then the club (slot 0) unless the player
// is in a vehicle, against the creatures and, when it hits none, the secret cells; a club hit
// throws a player who is moving vertically back up (PlayerVelY = -80). FollowerOverlapMode is 1
// during the scan (weapon hitboxes) and 0 at exit.
void update_follower_slots(Sim& g);

// ProcessPlayerContacts: once per frame; unless the player is blinking after a hurt, the player's
// body against the creatures (bounce, stomp or hurt); then against the 32 particles and the 20
// pickups on screen (slots 23..74), which act by their type.
void process_player_contacts(Sim& g);

// BuildEffectDrawList: the pickups on screen (slots 55..74) from the level's placed pickups inside
// the camera window, in table order, each bobbing (its sway steps on even SpritePassCounter); the
// rest of the slots freed unless all 20 are used.
void build_effect_draw_list(Sim& g);

// UpdateBurstParticles: particles (slots 23..54): life, motion, ground bounce, frames.
void update_burst_particles(Sim& g);

// TickDebrisSlots: score popups (slots 75..90) rise one pixel and lose one frame of life; freed
// at life 0.
void tick_debris_slots(Sim& g);

// TestHitboxOverlap: do the sprites in render slots `slot_a` and `slot_b` touch (their frames
// select FrameWidths / FrameHeights / FrameHotX)? Side results: scratch.landing_flag = 0 on
// entry; for a body contact (FollowerOverlapMode 0) where the upper sprite lands on the lower,
// scratch.landing_flag / landing_depth are set. Weapons (FollowerOverlapMode 1) use full widths.
bool test_hitbox_overlap(Sim& g, unsigned slot_a, unsigned slot_b);

// SpawnDebrisElement: a score popup of sprite `frame` in the first free popup slot (75..90) at the
// position of render slot `source_slot`, life 44 frames; frames 4Ah..5Ah add their
// BonusPointTable value to the score (also when the pool is full). scratch.last_debris_slot = the
// popup (unchanged when the pool is full). A popup over a pickup on screen collects that pickup.
void spawn_debris_element(Sim& g, u16 frame, unsigned source_slot);

// SpawnEffectBurst: `count` particles (0 = every free particle slot) at scratch.effect_origin_x/y
// with scratch.effect_frame, speeds fanning out from (`vel_x`, `vel_y`) (1/16 pixel per frame,
// 16-bit words): the horizontal one flips per particle, both drop by 16 after every second one.
// Returns the vertical speed the next particle would have had.
u16 spawn_effect_burst(Sim& g, u16 vel_x, u16 vel_y, u16 count);

// SpawnFourDebrisParticles: four random pickups fly out of the burst origin (a transmuted
// creature, a boss hit), fanning out from (32, -160).
void spawn_four_debris_particles(Sim& g);

// ComputePasswordCode: the level code of `value` (a level number, + 0Ah in expert mode), from
// cfg.password_seed (BiosSeed) and cfg.cpu_class.
u16 compute_password_code(Sim& g, u16 value);

}  // namespace pre2
