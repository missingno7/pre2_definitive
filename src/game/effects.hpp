// Effects: player contacts, items and rewards, score pop-ups, bursts and particles, the effect
// draw list, secret cells, the password code (recon c/effects.c without the boss pose routines,
// and TickDebrisSlots / UpdateBurstParticles of c/player.c; items-and-scoring.md, effects.md,
// triggers.md 4, passwords.md). Owner W2-4.
// Only the routines other modules or the runtime call are declared; docs/ROUTINE_MAP.md lists all.
#pragma once

#include "core/int.hpp"

namespace pre2 {

struct Sim;

// UpdateFollowerSlots (cs:88D7): the four projectile slots 2..5, then slot 0 while not in alt
// mode, each tested against the objects (ApplyFollowerHitToObjects) and, without a hit, against
// the cell-change records; a hit on slot 0 sets PlayerVelY = FFB0h while it is nonzero.
// FollowerOverlapMode is 1 during the scan and 0 at exit.
void update_follower_slots(Sim& g);

// ProcessPlayerContacts (cs:8295): once per frame; the player against the 52 pool slots 23..74
// (particles, then the effect draw list) and, unless hurt, against the children.
void process_player_contacts(Sim& g);

// BuildEffectDrawList (cs:8922): draw-list slots 55..74 from the effect sources inside the
// camera window (sway step on even SpritePassCounter), FFFFh terminators after the last one
// unless all 20 are used.
void build_effect_draw_list(Sim& g);

// UpdateBurstParticles (cs:60FE): particle slots 23..54: life, motion, tile bounce, frames.
void update_burst_particles(Sim& g);

// TickDebrisSlots (cs:60DF): pop-up slots 75..90: Y -1 and life -1, freed at life 0.
void tick_debris_slots(Sim& g);

// TestHitboxOverlap (cs:8D7B): boxes of render slots `slot_a` and `slot_b` (frame & 1FFFh selects
// FrameWidths / FrameHeights / FrameHotX). Returns the CF (true = overlap). Side results:
// scratch.landing_flag = 0 on entry; with FollowerOverlapMode 0 and slot_a standing on slot_b,
// scratch.landing_flag / landing_depth are set. FollowerOverlapMode 1 uses the full width.
bool test_hitbox_overlap(Sim& g, unsigned slot_a, unsigned slot_b);

// SpawnDebrisElement (cs:8875): first free pop-up slot (75..90) gets frame `frame` at the
// position of render slot `source_slot`, life 2Ch; codes 4Ah..5Ah add the score of BonusPointTable.
// scratch.last_debris_slot = the pop-up (unchanged when the pool is full). A source in the pool
// (slot >= 23) with a link retires that effect source (frame FFFFh).
void spawn_debris_element(Sim& g, u16 frame, unsigned source_slot);

// SpawnEffectBurst (cs:8D1B): `count` particles (0 = every free slot) at scratch.effect_origin_x/y
// with scratch.effect_frame, X seed `vel_x` (negated per particle), Y seed `vel_y`; the seeds
// shrink by 10h every second particle. Returns DX as the original leaves it (the Y seed).
u16 spawn_effect_burst(Sim& g, u16 vel_x, u16 vel_y, u16 count);

// SpawnFourDebrisParticles (cs:94F3): four single bursts at the effect origin with
// RandomDebrisFrame frames and a fan of seeds (20h / FF60h).
void spawn_four_debris_particles(Sim& g);

// ComputePasswordCode (cs:932F): the password code of `value` (a level number, +0Ah for expert),
// from cfg.password_seed (BiosSeed) and cfg.cpu_class.
u16 compute_password_code(Sim& g, u16 value);

}  // namespace pre2
