// Player: per-frame update, states, physics and tile collision, weapons launch, alt mode
// (recon c/player.c, MODULE3 cs:5850..6821; player.md, physics-and-collision.md). Owner W2-1.
// Only the routines other modules or the runtime call are declared; docs/ROUTINE_MAP.md lists all.
#pragma once

#include "core/int.hpp"
#include "game/tables/player.hpp"

namespace pre2 {

struct Sim;

// PlayerAnimPtr after one AdvancePlayerAnim step from kNoPlayerAnim: the original pointer ds:0002
// (STATE_MAP.md open question 1). Its low byte (02h) is what the attack tail reads for weapon 1;
// a further step from it is not reachable and traps.
inline constexpr tables::PlayerAnimRef kPlayerAnimPastNullRecord{0xFFFE};

// ---- UpdatePlayer (cs:5850), split at its two waits -------------------------------------------
//
// The original body runs: PlayerSprite = FFFFh; F1 / F2 hotkeys; TryShowCredits (credits screen,
// waits); WaitWhilePaused (P key, waits); PollInputState; facing, state dispatch, integrate,
// collision, render slot, timers. The runtime sequences it as:
//
//   if (update_player_begin(g)) {
//       // TryShowCredits gate (cs:247B): Ctrl+Alt+W held and no other key in KeyDownTable 01h..7Eh.
//       // If it passes: credits screen, WaitForButtonPressRelease, ClearDisplayPage,
//       // set_level_palette(g), then draw_status_bar_background(g) (the jb loc_589A not taken).
//       // WaitWhilePaused (cs:6294): if KeyDownTable[19h] (P) is set, wait for its release, the
//       // next press and that release (keyboard bytes keep arriving: input::keyboard_byte).
//       update_player_after_pause(g);
//   }

// UpdatePlayer head (cs:5850..loc_589A): PlayerSprite = FFFFh; F1 (KeyDownF1, RespawnState 0):
// TriggerPlayerRespawn and RespawnState -= 1; F2 (KeyDownF2): EndSignal = 1. Returns false when
// one of the hotkeys ended the player update for this frame (the waits and the rest are skipped),
// true to continue with the credits gate, the pause and update_player_after_pause.
bool update_player_begin(Sim& g);

// UpdatePlayer after WaitWhilePaused (the PollInputState call onwards, up to loc_5A8C): input
// sampling (input::poll_input_state), facing, InputAnimTable state, StateHandlers /
// AltStateHandlers dispatch or the alt momentum block, X / Y integrate, UpdatePlayerCollision,
// UpdatePlayerRenderSlot, the saturating timers. The dispatch CX is 0 (UpdateTerrainEntities
// leaves CX = 0 at the only call site).
void update_player_after_pause(Sim& g);

// UpdatePlayerProjectiles (cs:6210): the four projectile slots 2..5 (frame script, motion, kind
// handler); a slot without the drawn bit is freed.
void update_player_projectiles(Sim& g);

// AdvancePlayerAnim (cs:638B): one step of the script at slots.player.anim_ptr (every caller
// passes PlayerAnimPtr): a negative word is a relative jump; sets FrameFlagsRaw, PlayerFrameWord
// (mirror from PlayerFacing bit 7) and anim_ptr past the frame. anim_ptr == kNoPlayerAnim is the
// ds:0000 quirk (STATE_MAP.md open question 1).
void advance_player_anim(Sim& g);

// ApplyPlayerFriction (cs:6333): |PlayerVelX| toward 0 by 0Ch >> MotionShift, sign kept.
void apply_player_friction(Sim& g);

// EmitPlayerTrailAt (cs:5E41): trail record (x, y, frame 35h) at PopupRingHead; the head steps
// back one trail slot (trail 0 wraps to 4).
void emit_player_trail_at(Sim& g, u16 x, u16 y);

// FinishPlayerLanding (cs:64DF): JumpCooldown -1 (saturating), JumpFrame = 0, AirborneFlag = 2,
// LastLandY = PlayerY.
void finish_player_landing(Sim& g);

// TriggerPlayerRespawnCore (cs:65B3): nothing while RespawnState != 0; no lives left: EndSignal
// = 1; else Lives -1, Energy = 0, RespawnState = 2.
void trigger_player_respawn_core(Sim& g);

}  // namespace pre2
