// Role accessors of the growable pools (pre2_recon c/pools.c, c/pools.h; docs/WIDESCREEN_SIMULATION.md
// "Pools"). Classic simulation: every accessor is the original record of its fixed table, the
// count is the original capacity and nothing grows, so the original search orders and overflow
// behaviour are untouched. Widescreen simulation: a role starts at the reconstruction's initial
// capacity and doubles on demand up to its maximum (records.hpp kWide*Max); beyond it an
// allocation fails safely. The original records come first, then the extension records.
#pragma once

#include "core/int.hpp"
#include "game/records.hpp"
#include "game/state.hpp"
#include "game/view.hpp"

namespace pre2 {

// The role's current capacity (pre2_pool_count).
unsigned pool_count(const GameState& s, PoolKind kind);
// The original capacity (pre2_pool_original_count).
unsigned pool_original_count(PoolKind kind);
// The variant's maximum capacity.
unsigned pool_max_count(PoolKind kind);
// Doubles the role's capacity up to its maximum; false in the classic simulation or at the
// maximum (pre2_pool_grow). New extension records are free.
bool pool_grow(GameState& s, PoolKind kind);
// Records `index` as handed out (the high-water mark, pre2_pool_note_use); nothing while the
// pools do not grow.
void pool_note_use(GameState& s, PoolKind kind, unsigned index);
// pre2_pools_reset (ResetRenderSlots): the variant's initial capacities, high-water marks 0.
void pools_reset(GameState& s);

// Record `i` of a role and its render slot number.
CreatureSlot& creature_at(GameState& s, unsigned c);
unsigned creature_slot_number(unsigned c);
PoolSlot& particle_at(GameState& s, unsigned n);
unsigned particle_slot_number(unsigned n);
PoolSlot& draw_list_at(GameState& s, unsigned n);
unsigned draw_list_slot_number(unsigned n);
PopupSlot& popup_at(GameState& s, unsigned n);
unsigned popup_slot_number(unsigned n);
TerrainSlot& terrain_at(GameState& s, unsigned n);   // terrain projections only (0..15)
unsigned terrain_slot_number(unsigned n);
RopeDot& point_at(GameState& s, unsigned n);
// The spawner that placed creature c.
inline assets::Spawner& spawner_of(GameState& s, unsigned c) { return s.live.spawners.records[creature_at(s, c).owner.index]; }
// Read-only views of the same records (presentation readers such as the margin capture).
const CreatureSlot& creature_at(const GameState& s, unsigned c);
const PoolSlot& particle_at(const GameState& s, unsigned n);
const PoolSlot& draw_list_at(const GameState& s, unsigned n);
const TerrainSlot& terrain_at(const GameState& s, unsigned n);

// The render slots in the sprite pass's ascending role order (pre2_render_count /
// pre2_render_slot): slots 0..10, the creatures, the particles, the draw list, the pop-ups, the
// terrain projections (each with its extension next to it), then slots 98..115. Classic: 116
// entries, slot i at index i.
unsigned render_count(const GameState& s);
unsigned render_slot(const GameState& s, unsigned index);

// The particle or draw-list record behind render slot `slot`, or nullptr when the slot is not
// one of them (the contact walk's union and SpawnDebrisElement's source test).
PoolSlot* pool_record(GameState& s, unsigned slot);
bool is_draw_list_slot(unsigned slot);

}  // namespace pre2
