// Effects: what the player touches (creatures, pickups, hazards, exits, checkpoints), weapon hits
// on creatures and secret cells, bursts and score popups, the pickups on screen, the level code
// (recon c/effects.c without the boss pose routines, and TickDebrisSlots / UpdateBurstParticles of
// c/player.c; items-and-scoring.md, effects.md, triggers.md 4, passwords.md).
// Only the routines other modules or the runtime call are declared; docs/ROUTINE_MAP.md lists all.
#pragma once

#include <optional>

#include "core/int.hpp"
#include "game/records.hpp"

namespace pre2 {

struct Sim;

// The bones a hit throws out (a creature killed by a weapon, the player's lost energy): frame 46h,
// the first of the four spinning bone frames. The bursts start them with the drawn bit set.
inline constexpr u16 kBonesFrame = 0x46;
// Every burst of bones starts at this speed (1/16 px per frame; a fan spreads it), the player's
// from this far above his feet.
inline constexpr i16 kBonesSpeedX = 48;
inline constexpr i16 kBonesSpeedY = -128;
inline constexpr i16 kBonesAbovePlayer = 48;

// The weapons' hits of this frame: each thrown weapon (slots 2..5), then the swung club or hammer
// (slot 0) unless the player has the glider, against the creatures and, when it hits none, the
// secret cells; a swing that hits while the player moves vertically throws him back up (vertical
// speed -80). Original: UpdateFollowerSlots.
void hit_with_weapons(Sim& g);

// ProcessPlayerContacts: once per frame; unless the player is blinking after a hurt, the player's
// body against the creatures (bounce, stomp or hurt); then against the 32 particles and the 20
// pickups on screen (slots 23..74), which act by their type.
void process_player_contacts(Sim& g);

// Shows the level's pickups that lie in the camera window in render slots 55..74, in table order,
// each bobbing (its sway steps on even sprite passes); the rest of the slots are freed unless all 20
// are used. Original: BuildEffectDrawList.
void show_pickups_in_view(Sim& g);

// UpdateBurstParticles: particles (slots 23..54): life, motion, ground bounce, frames.
void update_burst_particles(Sim& g);

// TickDebrisSlots: score popups (slots 75..90) rise one pixel and lose one frame of life; freed
// at life 0.
void tick_score_popups(Sim& g);

// The rope dots: each steps along its angle, is drawn where it lands (XOR) and is freed: a dot
// lives for one frame. Original: UpdateEffectParticles.
void step_rope_dots(Sim& g);

// The flies around the hero: each moves toward him (away while they flee from the water tap) and
// is drawn. Original: UpdateFireflies.
void update_flies(Sim& g);

// How far a hitbox check reaches (the original's FollowerOverlapMode, 1 while the weapons are
// checked): a body contact with half the width of the box further left, and it also tells whether
// the upper sprite lands on the lower one; a weapon with the full width, and no landing.
enum class Reach : u8 { Body, Weapon };

// What TestHitboxOverlap found. The landing is decided before the horizontal test, so a body test
// can report one for boxes that do not touch; every caller reads it only after a touch.
struct Overlap {
    bool touching = false;
    bool landing = false;     // LandingFlag: the upper sprite lands on the lower one (Reach::Body)
    u8 landing_depth = 0;     // LandingDepth: how far (px) it reaches into it, when landing
    explicit constexpr operator bool() const { return touching; }
};

// TestHitboxOverlap: do the sprites in render slots `slot_a` and `slot_b` touch (their frames
// select FrameWidths / FrameHeights / FrameHotX)? The trace observes the last test's landing in
// scratch.landing_flag / landing_depth.
Overlap test_hitbox_overlap(Sim& g, unsigned slot_a, unsigned slot_b, Reach reach = Reach::Body);

// SpawnDebrisElement: a score popup of sprite `frame` in the first free popup slot (75..90) at the
// position of render slot `source_slot`, life 44 frames; frames 4Ah..5Ah add their
// BonusPointTable value to the score (also when the pool is full). Returns the popup's index in
// the popup pool, or nothing when the pool is full. A popup over a pickup on screen collects that
// pickup. The original also leaves the index in LastDebrisSlot, which a full pool does not change
// (the widescreen simulation sets it to "none"): scratch.last_popup_slot, read by kill_creature's
// quirk and the trace.
std::optional<unsigned> spawn_score_popup(Sim& g, u16 frame, unsigned source_slot);

// Where a burst starts and the frame word its particles show (the original passes them in
// EffectOriginX/Y and EffectFrame, which the trace observes: scratch.effect_origin_x/y and
// scratch.effect_frame keep the last burst's).
struct Burst {
    i16 x = 0;
    i16 y = 0;
    u16 frame = 0;
};

// SpawnEffectBurst: `count` particles (0 = every free particle slot) of `burst`, speeds fanning
// out from (`vel_x`, `vel_y`) (1/16 pixel per frame): the horizontal one flips per particle, both
// drop by 16 after every second one, and from the 14th particle on the horizontal one restarts
// from 0. Returns how many particles it placed.
unsigned spawn_effect_burst(Sim& g, const Burst& burst, i16 vel_x, i16 vel_y, u16 count);

// A fan of four single particles from (x, y), at the speeds (32, -160), (-32, -160), (16, -176),
// (-16, -176). SpawnFourDebrisParticles throws four random pickups (a creature hit by the bomb, a
// boss's defeat: each pickup drawn just before its particle); the minotaur's sparkles are the same
// fan of one frame word.
void spawn_four_pickups(Sim& g, i16 x, i16 y);
void spawn_four_particles(Sim& g, i16 x, i16 y, u16 frame);

inline constexpr u8 kHurtBlink = 44;   // PlayerHurtTimer: frames of blinking invulnerability
// While the hurt timer is still at this or more (the first half of the blink), the hurt state
// overrides the input (player.md 1.1).
inline constexpr u8 kHurtStateTimer = kHurtBlink / 2;

// The player is hurt and thrown at (`vel_x`, `vel_y`) (1/16 pixel per frame): kHurtBlink frames of
// blinking, and an attack under way is released. A creature's touch and the bosses' parts throw
// the player this way (what else is lost or reset is the caller's).
void knock_back_player(Sim& g, i16 vel_x, i16 vel_y);

// ComputePasswordCode: the level code of `value` (a level number, + 0Ah in expert mode), from
// cfg.password_seed (BiosSeed) and cfg.cpu_class.
u16 compute_password_code(Sim& g, u16 value);

}  // namespace pre2
