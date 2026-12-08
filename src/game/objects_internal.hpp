// Private declarations of the objects module (objects*.cpp): the routines of recon c/objects.c
// that only the objects files call (docs/ROUTINE_MAP.md "private to objects.hpp" rows).
// Children are named by their child index c (0..11 = render slot 11 + c); entities by their
// position in live.entities.records.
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

// AllocChildRecord's failure result: DI = 50A8h, one past the child slots (slot 23). The
// widescreen simulation's children reach index kWideChildMax - 1, so the sentinel lies past them.
inline constexpr unsigned kNoChild = kWideChildMax;

// Child c: 0..11 the original slots 11..22, 12.. the widescreen simulation's grown records
// (pools.hpp child_at; c/pools.c PRE2_POOL_CHILD).
inline ChildSlot& child_slot(Sim& g, unsigned c) { return child_at(g.st, c); }
inline assets::Entity& entity_at(Sim& g, EntityRef e) { return g.st.live.entities.records[e.index]; }
inline assets::Entity& owner_of(Sim& g, unsigned c) { return entity_at(g, child_slot(g, c).owner); }
inline unsigned child_render_slot(unsigned c) { return child_slot_number(c); }

// Word `index` of kChildScripts. The original walks DATA without a bound; leaving the heap is a
// read of memory that is not a script (entities.md 5): trapped.
u16 child_script_word(int index);

// ---- scripts, pools, culling, timers (objects.cpp) -----------------------------------------------
u16 compute_bob_offset(Sim& g, unsigned c, u8 tile);
void script_step_back(Sim& g, unsigned c);
void script_step_forward(Sim& g, unsigned c);
bool alloc_child_record(Sim& g, unsigned& child);
ChainDot* alloc_debris_record(Sim& g);
bool is_in_camera_window(Sim& g, u16 x, u16 y);
bool tick_entity_timer(assets::Entity& owner);
void child_death(Sim& g, unsigned c);
void child_fall_or_die(Sim& g, unsigned c);
void cull_child_at(Sim& g, unsigned c, u16 x, u16 y);
void cull_child_far_from_player(Sim& g, unsigned c);
void spawn_debris_line(Sim& g, const assets::Entity& owner, u8 angle, u8 dl);
void set_child_orbit_position(Sim& g, unsigned c);
void set_child_dir_to_player(Sim& g, unsigned c);

// ---- terrain response and child handlers (objects_children.cpp) ----------------------------------
void update_object_terrain(Sim& g, unsigned c);
void run_child_handler(Sim& g, tables::ChildHandler handler, unsigned c);

// ---- entity spawn handlers (objects_spawn.cpp); return the CF (true = nothing spawned) -----------
bool run_entity_handler(Sim& g, tables::EntityHandler handler, EntityRef e);

}  // namespace objects_detail
}  // namespace pre2
