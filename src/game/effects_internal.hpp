// Private declarations of the effects module (effects*.cpp): the routines of recon c/effects.c and
// c/player.c that only the effects files call (docs/ROUTINE_MAP.md "private to effects.hpp" rows).
// Render slots are named by their slot number (0..115); children by their child index c
// (0..11 = render slot 11 + c); cell-change records by their index in live.cell_changes.
#pragma once

#include "assets/level_records.hpp"
#include "core/int.hpp"
#include "game/output.hpp"
#include "game/pools.hpp"
#include "game/present.hpp"
#include "game/records.hpp"
#include "game/sim.hpp"

namespace pre2 {

namespace effects_detail {

// Child c (pools.hpp child_at: 0..11 the original slots, 12.. the widescreen simulation's).
inline unsigned child_render_slot(unsigned c) { return child_slot_number(c); }
inline assets::Entity& owner_of(Sim& g, unsigned c) {
    return g.st.live.entities.records[child_at(g.st, c).owner.index];
}

// audio_source(AUDIO_SRC_RECORD, rec, x, y) of the reconstruction: the record's position; `slot`
// is the record's render slot. The widescreen simulation's extension slots above FEh are
// reported as FFh (the field is an observation byte; the position is what the mixer uses).
inline AudioSource record_source(const SlotHeader& h, unsigned slot) {
    return AudioSource{AudioSourceKind::Record, false, s16(h.x), s16(h.y), static_cast<u8>(slot < 0xFF ? slot : 0xFF)};
}

// A write of FFFFh into the frame word of render slot `slot`; the generation moves when the
// slot held a record (scene identity rule (b)).
inline void free_render_slot(Sim& g, unsigned slot) {
    SlotHeader& h = g.st.slots.header(slot);
    const bool was_live = h.frame != kSlotFree;
    h.frame = kSlotFree;
    if (was_live) bump_slot_generation(g, slot);
}

// ---- pools (effects_pools.cpp) ---------------------------------------------------------------

// RandomDebrisFrame (cs:8C13): 2080h + r, r = NextWindRandom & 7Fh redrawn while r >= 5Fh.
u16 random_debris_frame(Sim& g);

// SpawnPlayerBurst (cs:867E): 6 * Energy + EnergyPieces (low byte) particles from
// (PlayerX, PlayerY - 30h); nothing when that low byte is 0.
void spawn_player_burst(Sim& g);

// ---- hits (effects_hits.cpp) -----------------------------------------------------------------

// ApplyFollowerHitToObjects (cs:8C21): follower render slot `slot` against the 12 children.
// Returns the CF (true = a child was hit; the follower is freed).
bool apply_follower_hit_to_objects(Sim& g, unsigned slot);

// DestroyObjectWithDebris (cs:8C72): child `c` (owner entity from its +6), hitter render slot
// `hitter` (its +5 bit 80h picks the knockback direction).
void destroy_object_with_debris(Sim& g, unsigned c, unsigned hitter);

// ---- cell changes (effects_cells.cpp) --------------------------------------------------------

// TriggerCellChangeGroup (cs:899E): follower render slot `slot` against the 80 cell-change
// records. Returns the CF (true = a cluster was applied).
bool trigger_cell_change_group(Sim& g, unsigned slot);

}  // namespace effects_detail
}  // namespace pre2
