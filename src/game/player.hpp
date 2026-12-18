// Player: per-frame update, states, physics and tile collision, attacks and projectiles, glider
// mode (recon c/player.c; player.md, physics-and-collision.md).
// Only the routines other modules or the runtime call are declared; docs/ROUTINE_MAP.md lists all.
#pragma once

#include "core/int.hpp"
#include "game/tables/player.hpp"

namespace pre2 {

struct Sim;

// The animation cursor after one step from kNoPlayerAnim (no script loaded): the original
// pointer to the second word of its data (STATE_MAP.md open question 1). Its low byte (02h) is
// what the attack tail reads for weapon 1; a further step from it is not reachable and traps.
inline constexpr tables::PlayerAnimRef kPlayerAnimPastNullRecord{0xFFFE};

// ---- the player update (Original: UpdatePlayer), split at its two waits -----------------------
//
// The original body runs: hide the player sprite; the F1 / F2 keys; the credits gate (credits
// screen, waits); the pause (P key, waits); input polling, facing, the state, the move,
// collision, the glider sprite, the timers. The runtime sequences it as:
//
//   if (update_player_begin(g)) {
//       // The credits gate (Original: TryShowCredits): Ctrl+Alt+W held and no other key in the
//       // key table 01h..7Eh. If it passes: credits screen, WaitForButtonPressRelease,
//       // ClearDisplayPage, set_level_palette(g), then draw_status_bar_background(g).
//       // The pause (Original: WaitWhilePaused): if P is held, wait for its release, the next
//       // press and that release (key bytes keep arriving: input::keyboard_byte).
//       update_player_after_pause(g);
//   }

// The head of the player update: hides the player sprite; F1 (while alive) gives up this life,
// F2 abandons the game. Returns false when one of these keys ended the player update for this
// frame (the waits and the rest are skipped), true to continue with the credits gate, the pause
// and update_player_after_pause.
bool update_player_begin(Sim& g);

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

// Original: EmitPlayerTrailAt. A dust record (frame 35h) at (x, y) at the head of the 5-record
// trail ring; the head steps back one record, from the first to the last.
void emit_player_trail_at(Sim& g, i16 x, i16 y);

// Original: FinishPlayerLanding. The jump cooldown counts down (stopping at 0), the jump starts
// over, the player is marked landed, and the landing height is remembered.
void finish_player_landing(Sim& g);

// Original: TriggerPlayerRespawnCore. A life is lost: nothing while a respawn is already under
// way; with no lives left the game ends (EndSignal = 1); else lives -1, energy 0, and the respawn
// starts (RespawnState 2).
void trigger_player_respawn_core(Sim& g);

}  // namespace pre2
