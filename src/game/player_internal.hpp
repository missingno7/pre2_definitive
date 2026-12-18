// Private declarations shared by the player translation units (player*.cpp). Not part of the
// module interface: game/player.hpp is. Recon c/player.c and UpdatePlayerRenderSlot of c/level.c.
#pragma once

#include "core/int.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/tables/physics.hpp"
#include "game/tables/player.hpp"

namespace pre2 {

// ---- positions and speeds as numbers ----------------------------------------------------------
//
// The slot records store positions and speeds as 16-bit words. The player rules treat them as
// signed numbers (a position may be above or left of the map; speeds point both ways), so they
// are read through these accessors. Arithmetic on the i16 results that is stored back into a
// field, or into an i16, keeps its low 16 bits: the word arithmetic of the original game.

template <class Record> constexpr i16 x_of(const Record& r) { return static_cast<i16>(r.x); }
template <class Record> constexpr i16 y_of(const Record& r) { return static_cast<i16>(r.y); }
template <class Record> constexpr i16 vel_x_of(const Record& r) { return static_cast<i16>(r.vel_x); }
template <class Record> constexpr i16 vel_y_of(const Record& r) { return static_cast<i16>(r.vel_y); }

// Speeds are in 1/16 pixel per frame. The whole pixels a speed moves in one frame round toward
// minus infinity: +1..+15 move 0 px, -1..-15 move one pixel left (physics-and-collision.md 1).
// Every position update of the player and the projectiles uses this step.
constexpr i16 pixel_step(i16 speed) { return static_cast<i16>(speed >> 4); }

// The 16-px tile row or column that holds a pixel coordinate (negative above / left of the map).
constexpr i16 tile_of(i16 pixel) { return static_cast<i16>(pixel >> 4); }

// The facing word is +1 (right), -1 (left) or 0 (not yet chosen in this life). Frames are
// mirrored from bit 7 of its low byte, i.e. exactly when it is -1.
inline bool faces_left(const PlayerSlot& p) { return (p.facing & 0x0080) != 0; }
inline u16 facing_mirror(const PlayerSlot& p) { return faces_left(p) ? kFrameMirror : u16{0}; }
// The body sprite is drawn mirrored (facing left when it was set).
inline bool body_mirrored(const SlotHeader& r) { return (r.frame & kFrameMirror) != 0; }

// ---- states, scripts and flight bits -----------------------------------------------------------

// Player states (InputAnimTable values; also the animation key the handlers pass on).
inline constexpr u8 kStateHurt = 8;
// In vehicle mode the state's animation script is AnimSeqPtrTable[state + kVehicleScripts].
inline constexpr u8 kVehicleScripts = 0x20;

// per_life.player_air_flags in vehicle mode (normal mode never sets them).
inline constexpr u8 kFlying = 0x01;      // in flight: glide gravity (+4 per frame, 1/8 the cap)
inline constexpr u8 kFlightDive = 0x02;  // diving or stalling this frame: full gravity

// The vehicle takes off after a run-up of this many frames at speed (per_life.stroke_counter),
// with this much lift (per_life.momentum_counter: frames of climb).
inline constexpr u8 kVehicleTakeOffRunUp = 24;
inline constexpr u8 kVehicleTakeOffLift = 24;

// ---- state the player routines share with the rest of the game -------------------------------

// The word at the very start of the original's data segment (image value 0x5651; STATE_MAP.md
// open question 1). Two original pointers that are never set point at it: an unset player
// animation script reads it as a frame word, and the head bump's ceiling-push record reads it as
// its X and may move it by 16 px. Session state, never reset.
inline u16& null_record_x(Sim& g) { return g.st.session.null_record_x; }

// The next word of that data (image 0x5756): the ceiling-push record's Y. Nothing writes it.
inline constexpr u16 kNullRecordY = 0x5756;

// Asks the presenter to redraw the whole view next frame (PrevCameraCol = the 0x55AA request).
inline void request_full_redraw(Sim& g) { g.st.present.prev_camera_col = 0x55AA; }

// ---- slot frame writes with the identity rules ---------------------------------------------------

// Writes the frame word of render slot `slot` (header `h`): a write that frees a live slot or
// fills a free one bumps the slot generation (scene.hpp rules (a), (b)).
inline void write_slot_frame(Sim& g, unsigned slot, SlotHeader& h, u16 frame) {
    const u16 old = h.frame;
    h.frame = frame;
    if (old != frame && (old == kSlotFree || frame == kSlotFree)) bump_slot_generation(g, slot);
}

// The player sprite (slot 0): the swung club, or in vehicle mode the vehicle drawn over the body.
// update_player_begin hides it and the attack or vehicle code shows it again later in the same
// update, every frame, so the hidden state between the two writes is never drawn. The identity of
// this slot therefore follows what the sprite pass sees, not these writes (scene.hpp rule (e);
// draw_sprite_objects).
inline void set_player_sprite(Sim& g, u16 frame) { g.st.slots.attack.frame = frame; }

// ---- animation (player_anim.cpp) --------------------------------------------------------------

// `script` is the AnimSeqPtrTable index: the state, plus kVehicleScripts in vehicle mode.
void set_player_anim(Sim& g, u8 key, u8 script);          // SetPlayerAnim (keyed by CurrentAnimId)
void set_player_anim_locked(Sim& g, u8 key, u8 script);   // SetPlayerAnimLocked (keyed by SubAnimKey)
void show_first_frame_of_script(Sim& g, u8 script);       // IdleAnimFromDispatch
// The low byte of the animation cursor as the original stored it (a data address): read by the
// attack tail for the club of weapon 1 (STATE_MAP.md open question 2).
u8 player_anim_cursor_low_byte(const Sim& g);

// ---- physics and small helpers (player_states.cpp) -------------------------------------------

void apply_player_acceleration(Sim& g, i16 speed_limit);
void apply_wind_drift(Sim& g);
void apply_player_gravity(Sim& g, i16 fall_speed_limit);
void apply_air_motion_anim(Sim& g);
void set_player_airborne(Sim& g);
void block_player_horizontal(Sim& g);
void increment_charge_level(Sim& g);
void maybe_emit_player_trail(Sim& g);
void emit_player_trail(Sim& g);
void trigger_player_respawn(Sim& g);

// ---- state handlers (player_states.cpp, player_weapons.cpp) ----------------------------------

// Runs the handler of the selected state. `key` is the animation key the handler passes on (the
// state), `script` the animation script index (see set_player_anim).
void dispatch_player_state(Sim& g, tables::PlayerStateHandler handler, u8 key, u8 script);
void update_player_state_attack(Sim& g, u8 key, u8 script);

// ---- collision (player_collision.cpp) --------------------------------------------------------

void update_player_collision(Sim& g);
// The height of a body frame as the original reads it from its frame-height table, including the
// one reachable read past the table's end.
u8 frame_height_as_read(const Sim& g, u16 frame);

// ---- render slot (player.cpp) ----------------------------------------------------------------

void update_player_render_slot(Sim& g);

}  // namespace pre2
