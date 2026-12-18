// Private declarations of the creature module (objects*.cpp): spawners placing creatures, the
// creatures' behaviour, their animation scripts, the creature and rope-dot pools, culling and
// timers (docs/ROUTINE_MAP.md "private to objects.hpp" rows).
//
// Words (docs/GLOSSARY.md): a `spawner` is a creature's spawn point placed in the level
// (assets::Entity); a `creature` is a live enemy (ChildSlot), named by its index c: 0..11 in the
// classic game (render slots 11..22), 12.. the widescreen simulation's grown records. The
// reconstruction calls them entity and child.
#pragma once

#include "assets/level_records.hpp"
#include "core/int.hpp"
#include "game/pools.hpp"
#include "game/present.hpp"
#include "game/records.hpp"
#include "game/sim.hpp"
#include "game/tables/entities.hpp"

namespace pre2 {

namespace objects_detail {

// alloc_child_record's "no creature": one past the last creature record the widescreen
// simulation can grow to (the original answers with the address of the slot after its 12).
inline constexpr unsigned kNoChild = kWideChildMax;

// Creature c (pools.hpp child_at; c/pools.c PRE2_POOL_CHILD).
inline ChildSlot& child_slot(Sim& g, unsigned c) { return child_at(g.st, c); }
inline assets::Entity& entity_at(Sim& g, EntityRef e) { return g.st.live.entities.records[e.index]; }
inline assets::Entity& owner_of(Sim& g, unsigned c) { return entity_at(g, child_slot(g, c).owner); }
inline unsigned child_render_slot(unsigned c) { return child_slot_number(c); }

// Spawner flag bits are set and cleared in place.
inline void set_flags(u8& flags, u8 bits) { flags = static_cast<u8>(flags | bits); }
inline void clear_flags(u8& flags, u8 bits) { flags = static_cast<u8>(flags & ~bits); }

// ---- positions and speeds ------------------------------------------------------------------------
//
// Positions are pixels and speeds 1/16 pixel per frame, both stored as 16-bit patterns that the
// game reads as signed. Differences of positions wrap at 16 bits, as the original's do.

inline constexpr int kTilePx = 16;
inline constexpr u16 kMapRow = 0x100;   // a map cell one row down: cell = row * 256 + column

// Adds `amount` to a 16-bit position or speed, wrapping as the original's arithmetic does.
inline void wrapping_add(u16& value, int amount) { value = static_cast<u16>(value + amount); }

// The whole-pixel step of a speed: speed / 16, rounded toward minus infinity.
inline int pixel_step(u16 speed) { return static_cast<i16>(speed) >> 4; }

// A spawner parameter in signed pixels per frame as a speed (1/16 px per frame).
inline u16 speed_from_px(u8 signed_px) { return static_cast<u16>(static_cast<i8>(signed_px) * 16); }

// `a - b` as the signed 16-bit difference the original compares.
inline int signed_delta(u16 a, u16 b) { return static_cast<i16>(a - b); }

// |a - b| in pixels, compared unsigned. A difference of exactly -32768 has no positive
// counterpart in 16 bits and stays 0x8000, the largest distance.
inline u16 pixel_distance(u16 a, u16 b) {
    const int d = signed_delta(a, b);
    return static_cast<u16>(d < 0 ? -d : d);
}

// That distance in tiles, as the byte the creatures compare with their trigger ranges: only the
// low 8 bits of the tile count are kept, so a player 4096 px away reads as 0 tiles (and 0x8000, read
// as negative, as 0 too). Reachable only in levels wider than 256 tiles, which none is.
inline u8 tile_distance(u16 a, u16 b) { return static_cast<u8>(static_cast<i16>(pixel_distance(a, b)) >> 4); }

// The player's position, read as signed.
inline i16 player_x(const Sim& g) { return static_cast<i16>(g.st.slots.player.x); }
inline i16 player_y(const Sim& g) { return static_cast<i16>(g.st.slots.player.y); }

// The tile coordinate of a position: pixel / 16, rounded toward minus infinity.
inline int tile_of(u16 coord) { return static_cast<i16>(coord) >> 4; }

// The map cell holding a pixel position. Row and column keep their low byte only, so a position
// left of or above the map reads the far side of it.
inline u16 cell_at(u16 x, u16 y) { return static_cast<u16>(((tile_of(y) & 0xFF) << 8) | (tile_of(x) & 0xFF)); }
inline u16 cell_above(u16 cell) { return static_cast<u16>(cell - kMapRow); }

// ---- facing ----------------------------------------------------------------------------------------
//
// A waiting creature faces the player with a horizontal speed of +1 or -1 (0xFFFF). +1 rounds down
// to no movement; 0xFFFF would move it 1 px left per frame, so the motion step skips exactly that
// speed. The sign bit of the speed is the sprite's mirror bit.

inline constexpr u16 kFaceRight = 1;
inline constexpr u16 kFaceLeft = 0xFFFF;

inline bool faces_left(const ChildSlot& creature) { return (creature.facing() & kFlagsMirror) != 0; }

// `speed`, negated when `left` holds.
inline u16 directed(u16 speed, bool left) { return left ? static_cast<u16>(-speed) : speed; }

// Word `index` of kChildScripts. The original walks the scripts without a bound; leaving them is
// a read of memory that is not a script (entities.md 5): trapped.
u16 child_script_word(int index);

// ---- scripts, pools, culling, timers (objects.cpp) -----------------------------------------------
int child_slope_offset(Sim& g, unsigned c, u8 tile);
void script_step_back(Sim& g, unsigned c);
void script_step_forward(Sim& g, unsigned c);
bool alloc_child_record(Sim& g, unsigned& child);
ChainDot* alloc_debris_record(Sim& g);
bool is_in_camera_window(Sim& g, u16 x, u16 y);
bool tick_entity_period(assets::Entity& spawner);
void free_creature_slot(Sim& g, unsigned c);
void retire_creature(Sim& g, unsigned c);
void update_dying_creature(Sim& g, unsigned c);
void cull_far_creature(Sim& g, unsigned c, u16 x, u16 y);
void cull_far_creature(Sim& g, unsigned c);
void spawn_debris_line(Sim& g, const assets::Entity& spawner, u8 angle, u8 length);
void swing_pendulum_to_angle(Sim& g, unsigned c);
void face_player(Sim& g, unsigned c);

// ---- terrain response and creature behaviour (objects_children.cpp) ------------------------------
void update_object_terrain(Sim& g, unsigned c);
void run_child_handler(Sim& g, tables::ChildHandler handler, unsigned c);

// ---- spawners (objects_spawn.cpp); true when a creature was placed --------------------------------
bool run_entity_handler(Sim& g, tables::EntityHandler handler, EntityRef e);

}  // namespace objects_detail
}  // namespace pre2
