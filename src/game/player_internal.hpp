// Private declarations shared by the player translation units (player*.cpp). Not part of the
// module interface: game/player.hpp is. Recon c/player.c and UpdatePlayerRenderSlot of c/level.c.
#pragma once

#include "core/int.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/tables/physics.hpp"
#include "game/tables/player.hpp"

namespace pre2 {

// ---- state the player routines share with the rest of the game (requested from the owners) -----

// The word at ds:0000: image 5651h (the bytes that precede the DATA segment's first byte in the
// image; STATE_MAP.md open question 1). AdvancePlayerAnim reads it as the script word of
// PlayerAnimPtr 0000h, CeilingTileHeadBump reads it as the X of the record at CeilingPushPtr
// (never written, 0) and its push branch moves it by +-10h. Session state, never reset.
// Requested field: SessionState::null_record_x (u16, default 0x5651).
inline u16& null_record_x(Sim& g) { return g.st.session.null_record_x; }

// The word at ds:0002 (image 5756h): the Y of the CeilingPushPtr record. Nothing writes it.
inline constexpr u16 kNullRecordY = 0x5756;

// PrevCameraCol = 55AAh (full redraw request; PresentState). Requested field:
// PresentState::prev_camera_col (u16).
inline void request_full_redraw(Sim& g) { g.st.present.prev_camera_col = 0x55AA; }

// ---- slot frame writes with the identity rules ---------------------------------------------------

// Writes the frame word of render slot `slot` (header `h`): a write that frees a live slot or
// fills a free one bumps the slot generation (scene.hpp rules (a), (b)).
inline void write_slot_frame(Sim& g, unsigned slot, SlotHeader& h, u16 frame) {
    const u16 old = h.frame;
    h.frame = frame;
    if (old != frame && (old == kSlotFree || frame == kSlotFree)) bump_slot_generation(g, slot);
}

// PlayerSprite (slot 0 frame word): the player's overlay (the swung weapon; in alt mode the
// upper part of the flying pose). UpdatePlayer frees it at its head and the weapon or alt-mode
// code writes it again later in the same update, every frame, so the free state between the two
// writes is never drawn. The identity of this slot therefore follows what the sprite pass sees,
// not these writes (scene.hpp rule (e); draw_sprite_objects).
inline void set_player_sprite(Sim& g, u16 frame) { g.st.slots.attack.frame = frame; }

// ---- animation (player_anim.cpp) --------------------------------------------------------------

// `seq` is the AnimSeqPtrTable index: the dispatch BX / 2 (2*state, +40h in alt mode).
void set_player_anim(Sim& g, u8 key, u8 seq);          // SetPlayerAnim (keyed by CurrentAnimId)
void set_player_anim_locked(Sim& g, u8 key, u8 seq);   // SetPlayerAnimLocked (keyed by SubAnimKey)
void idle_anim_from_dispatch(Sim& g, u8 seq);          // IdleAnimFromDispatch (loc_5DED)
// Low byte of the original PlayerAnimPtr value (7B9Fh + 2 * index; 00h / 02h for the ds:0000
// pointers): read by the attack tail for weapon 1 (STATE_MAP.md open question 2).
u8 player_anim_ptr_low_byte(const Sim& g);

// ---- physics and small helpers (player_states.cpp) -------------------------------------------

void apply_player_acceleration(Sim& g, u16 bp);
void apply_wind_drift(Sim& g);
void apply_player_gravity(Sim& g, u16 bp);
void apply_air_motion_anim(Sim& g);
void set_player_airborne(Sim& g);
void block_player_horizontal(Sim& g);
void increment_charge_level(Sim& g);
void maybe_emit_player_trail(Sim& g);
void emit_player_trail(Sim& g);
void trigger_player_respawn(Sim& g);

// ---- state handlers (player_states.cpp, player_weapons.cpp) ----------------------------------

// AL = state (or the key the caller passes), seq = dispatch BX / 2. The dispatch SI is the player
// record and CX is 0 at every call (update_player_after_pause): both are constants inside.
void dispatch_player_state(Sim& g, tables::PlayerStateHandler handler, u8 al, u8 seq);
void update_player_state_attack(Sim& g, u8 al, u8 seq);

// ---- collision (player_collision.cpp) --------------------------------------------------------

void update_player_collision(Sim& g);
// Frame height of a frame word as FrameHeights[(frame & 1FFFh) * 2] reads it.
u8 frame_height_as_read(const Sim& g, u16 frame);

// ---- render slot (player.cpp) ----------------------------------------------------------------

void update_player_render_slot(Sim& g);

}  // namespace pre2
