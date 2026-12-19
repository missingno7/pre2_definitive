// Player: per-frame update, states, physics and tile collision, attacks and projectiles, glider
// mode (recon c/player.c; player.md, physics-and-collision.md).
// Only the routines other modules or the runtime call are declared; docs/ROUTINE_MAP.md lists all.
#pragma once

#include "core/int.hpp"
#include "game/tables/player.hpp"

namespace pre2 {

struct Sim;

// ---- where the player's state lives ------------------------------------------------------------
//
// The hero's state is spread over the game state by when the original resets it:
//
//   slots.player          the body (render slot 1): position, speeds, facing, the body frame and
//                         its animation (PlayerAnim key, script cursor), the hurt timer (blink)
//   slots.overlay         the sprite over the body (render slot 0): the swung weapon or the hang
//                         glider; hidden and redrawn by every player update (set_player_overlay)
//   slots.projectiles     the thrown axes (render slots 2..5)
//   per_life.player       per life: the jump, the fall, the attack's timers and charge, the glider
//                         mode and its run-up and lift, the ground contact, the food pieces toward
//                         the next heart (energy_pieces)
//   life.energy           the hearts (0..3; 3 at the start of a life)
//   game                  for the whole game: lives, the weapon, its attack power, the score
//   session.glider_pitch  the glider's tilt (0..6, 3 is level flight); never reset
//
// The hearts and the pieces are read together only by the energy scatter (effects_pools.cpp) and
// the HUD, so they have no shared accessor.

// The animation cursor after one step from kNoPlayerAnim (no script loaded): the original
// pointer to the second word of its data (STATE_MAP.md open question 1). Its low byte (02h) is
// what the attack tail reads for weapon 1; a further step from it is not reachable and traps.
inline constexpr tables::PlayerAnimRef kPlayerAnimPastNullRecord{0xFFFE};

// The crouched walk's top speed (1/16 px per frame).
inline constexpr i16 kCrouchWalkSpeed = 32;

// ---- the player update (Original: UpdatePlayer), split at its two waits -----------------------
//
// The original body runs: hide the player's overlay; the F1 / F2 keys; the credits gate (credits
// screen, waits); the pause (P key, waits); input polling, facing, the state, the move,
// collision, the glider sprite, the timers. The runtime sequences it as:
//
//   update_player_begin(g);
//   if (!life_keys_end_frame(g)) {   // input.hpp
//       // The credits gate (Original: TryShowCredits): Ctrl+Alt+W held and no other key in the
//       // key table 01h..7Eh. If it passes: credits screen, WaitForButtonPressRelease,
//       // ClearDisplayPage, set_level_palette(g), then draw_status_bar_background(g).
//       // The pause (Original: WaitWhilePaused): if P is held, wait for its release, the next
//       // press and that release (key bytes keep arriving: input::keyboard_byte).
//       update_player_after_pause(g);
//   }

// The head of the player update: hides the player's overlay (slots.overlay).
void update_player_begin(Sim& g);

// The rest of the player update: polls the input (input::poll_input_state), turns the player,
// selects the state from the input and runs its handler (or, flying in glider mode, the flight
// control), moves, collides, places the glider sprite and counts down the timers.
void update_player_after_pause(Sim& g);

// Original: UpdatePlayerProjectiles. The four projectile slots: each in flight moves, animates
// and feels its kind's vertical pull; one not drawn last frame is removed.
void update_player_projectiles(Sim& g);

// Original: AdvancePlayerAnim. One step of the player's animation script: sets the body frame
// (mirrored when facing left) and the script flags (per_life.player.frame_flags_raw), and moves the
// cursor past the frame. A negative script word jumps back once. With no script loaded
// (kNoPlayerAnim) it reads the original's null data word (STATE_MAP.md open question 1).
void advance_player_anim(Sim& g);

// Original: ApplyPlayerFriction. The X speed shrinks toward 0 by 12 >> motion_shift, keeping its
// sign.
void apply_player_friction(Sim& g);

// A puff of dust (frame 35h) at (x, y), in the next of the five dust slots (the ring's head steps
// back one record, from the first to the last). Also the spark of a weapon hitting a secret.
// Original: EmitPlayerTrailAt.
void emit_dust_at(Sim& g, i16 x, i16 y);

// Original: FinishPlayerLanding. The jump cooldown counts down (stopping at 0), the jump starts
// over, the player is marked landed, and the landing height is remembered.
void finish_player_landing(Sim& g);

// The player dies (a deadly tile, the last energy gone, F1): nothing while a respawn is already
// under way; with no lives left the game ends (EndSignal = 1); else a life is lost, energy 0, and
// the respawn starts (RespawnState 2). Original: TriggerPlayerRespawn / TriggerPlayerRespawnCore.
void kill_player(Sim& g);

}  // namespace pre2
