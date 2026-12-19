// Private declarations of the creature module (objects*.cpp): spawners placing creatures, the
// creatures' behaviour, their animation scripts, the creature and rope-dot pools, culling and
// timers (docs/ROUTINE_MAP.md "private to objects.hpp" rows).
//
// Words (docs/GLOSSARY.md): a `spawner` is a creature's spawn point placed in the level
// (assets::Spawner); a `creature` is a live enemy (CreatureSlot), named by its index c: 0..11 in the
// classic game (render slots 11..22), 12.. the widescreen simulation's grown records. The
// reconstruction calls them entity and child.
#pragma once

#include <optional>

#include "assets/level_records.hpp"
#include "core/int.hpp"
#include "game/pools.hpp"
#include "game/present.hpp"
#include "game/records.hpp"
#include "game/sim.hpp"
#include "game/tables/entities.hpp"

namespace pre2 {

namespace objects_detail {

// Creature c (pools.hpp creature_at; c/pools.c PRE2_POOL_CHILD).
inline CreatureSlot& creature_slot(Sim& g, unsigned c) { return creature_at(g.st, c); }
inline assets::Spawner& spawner_at(Sim& g, SpawnerRef e) { return g.st.live.spawners.records[e.index]; }

// Spawner flag bits are set and cleared in place.
inline void set_flags(u8& flags, u8 bits) { flags = static_cast<u8>(flags | bits); }
inline void clear_flags(u8& flags, u8 bits) { flags = static_cast<u8>(flags & ~bits); }

// ---- positions and speeds ------------------------------------------------------------------------
//
// Positions are signed pixels and speeds signed 1/16 pixels per frame, both 16-bit. Sums and
// differences of positions wrap at 16 bits, as the original's do.

inline constexpr int kTilePx = 16;

// A spawner parameter in signed pixels per frame as a speed (1/16 px per frame).
inline i16 speed_from_px(i8 px) { return px * 16; }

// `a - b` as the signed 16-bit difference the original compares (it wraps).
inline i16 signed_delta(i16 a, i16 b) { return wrap16(a - b); }

// |a - b| in pixels, compared unsigned. A difference of exactly -32768 has no positive
// counterpart in 16 bits and stays 0x8000, the largest distance.
inline u16 pixel_distance(i16 a, i16 b) {
    const i16 d = signed_delta(a, b);
    return as_unsigned(d < 0 ? wrap16(-d) : d);
}

// That distance in tiles, as the byte the creatures compare with their trigger ranges: only the
// low 8 bits of the tile count are kept, so a player 4096 px away reads as 0 tiles (and 0x8000, read
// as negative, as 0 too). Reachable only in levels wider than 256 tiles, which none is.
inline u8 tile_distance(i16 a, i16 b) { return static_cast<u8>(static_cast<i16>(pixel_distance(a, b)) >> 4); }

// The player's position.
inline i16 player_x(const Sim& g) { return g.st.slots.player.x; }
inline i16 player_y(const Sim& g) { return g.st.slots.player.y; }


// ---- facing ----------------------------------------------------------------------------------------
//
// A waiting creature faces the player with a horizontal speed of +1 or -1. +1 rounds down to no
// movement; -1 would move it 1 px left per frame, so the motion step skips exactly that speed.
// The sign bit of the speed is the sprite's mirror bit.

inline constexpr i16 kFaceRight = 1;
inline constexpr i16 kFaceLeft = -1;

inline bool faces_left(const CreatureSlot& creature) { return creature.faces_left(); }

// `speed`, negated when `left` holds (-32768 stays itself, as in 16 bits).
inline i16 directed(i16 speed, bool left) { return left ? wrap16(-speed) : speed; }

// Word `index` of kCreatureScripts. The original walks the scripts without a bound; leaving them is
// a read of memory that is not a script (entities.md 5): trapped.
u16 creature_script_word(int index);

// ---- scripts, pools, culling, timers (objects.cpp) -----------------------------------------------
int creature_slope_offset(Sim& g, unsigned c, u8 tile);
void script_step_back(Sim& g, unsigned c);
void script_step_forward(Sim& g, unsigned c);
std::optional<unsigned> alloc_creature(Sim& g);
RopeDot* alloc_rope_dot(Sim& g);
bool is_in_camera_window(Sim& g, i16 x, i16 y);
bool tick_spawner_period(assets::Spawner& spawner);
void free_creature_slot(Sim& g, unsigned c);
void retire_creature(Sim& g, unsigned c);
void update_dying_creature(Sim& g, unsigned c);
void cull_far_creature(Sim& g, unsigned c, i16 x, i16 y);
void cull_far_creature(Sim& g, unsigned c);
void spawn_rope_dots(Sim& g, const assets::Spawner& spawner, u8 angle, u8 length);
void swing_pendulum_to_angle(Sim& g, unsigned c);
void face_player(Sim& g, unsigned c);

// ---- terrain response and creature behaviour (objects_children.cpp) ------------------------------
void update_object_terrain(Sim& g, unsigned c);
// `script_events`: the events of the frame its script just played (kinds 10 and 11 wait for one).
void run_creature_handler(Sim& g, tables::CreatureHandler handler, unsigned c, u8 script_events);

// ---- spawners (objects_spawn.cpp); the creature placed, if any -----------------------------------
std::optional<unsigned> run_spawner_handler(Sim& g, tables::SpawnerHandler handler, SpawnerRef e);

}  // namespace objects_detail
}  // namespace pre2
