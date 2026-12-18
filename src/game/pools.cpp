// Role accessors of the growable pools (pools.hpp): pre2_recon c/pools.c on the typed slots.
#include "game/pools.hpp"

#include <array>

namespace pre2 {

namespace {

constexpr std::size_t index_of(PoolKind k) { return static_cast<std::size_t>(k); }

// Capacities per role, in PoolKind order (Creature, Particle, DrawList, Popup, Point, Terrain): the
// original table sizes, the widescreen simulation's starting sizes and its maximums
// (c/pools.c original_count, initial_count, maximum_count).
constexpr std::array<u16, kPoolKindCount> kOriginalCount = {kCreatureSlots, kParticleSlots, kDrawListSlots,
                                                            kPopupSlots, kRopeDotCount, kTerrainDrawSlots};
constexpr std::array<u16, kPoolKindCount> kInitialCount = {24, 64, 70, 32, 40, 16};
constexpr std::array<u16, kPoolKindCount> kMaximumCount = {kWideCreatureMax, kWideParticleMax, kWideDrawListMax,
                                                           kWidePopupMax, kWidePointMax, kWideTerrainMax};

}  // namespace

unsigned pool_original_count(PoolKind kind) { return kOriginalCount[index_of(kind)]; }
unsigned pool_max_count(PoolKind kind) { return kMaximumCount[index_of(kind)]; }

unsigned pool_count(const GameState& s, PoolKind kind) {
    if (!s.view.pools_grow()) return kOriginalCount[index_of(kind)];
    const u16 n = s.view.pool_count[index_of(kind)];
    return n != 0 ? n : kInitialCount[index_of(kind)];
}

bool pool_grow(GameState& s, PoolKind kind) {
    if (!s.view.pools_grow()) return false;
    const unsigned n = pool_count(s, kind);
    const unsigned max = kMaximumCount[index_of(kind)];
    if (n >= max) return false;
    const unsigned next = n * 2 < max ? n * 2 : max;
    s.view.pool_count[index_of(kind)] = static_cast<u16>(next);
    for (unsigned i = n; i < next; ++i) {
        switch (kind) {
        case PoolKind::Creature: creature_at(s, i).frame = kSlotFree; break;
        case PoolKind::Particle: particle_at(s, i).frame = kSlotFree; break;
        case PoolKind::DrawList: draw_list_at(s, i).frame = kSlotFree; break;
        case PoolKind::Popup: popup_at(s, i).frame = kSlotFree; break;
        case PoolKind::Point: point_at(s, i).x = kRopeDotFree; break;
        case PoolKind::Terrain: terrain_at(s, i).frame = kSlotFree; break;
        }
    }
    return true;
}

void pool_note_use(GameState& s, PoolKind kind, unsigned index) {
    if (!s.view.pools_grow()) return;   // the original pools keep no mark
    u16& h = s.view.pool_highwater[index_of(kind)];
    if (index + 1 > h) h = static_cast<u16>(index + 1);
}

void pools_reset(GameState& s) {
    s.view.pool_count.fill(0);
    s.view.pool_highwater.fill(0);
    if (!s.view.pools_grow()) return;
    s.view.pool_count = kInitialCount;
    // The records past the original ones start free (reset_render_slots frees the slots; the
    // point records are freed by ResetLevelState's free_chain_dots and here).
    for (unsigned i = kRopeDotCount; i < kWidePointMax; ++i) point_at(s, i).x = kRopeDotFree;
}

CreatureSlot& creature_at(GameState& s, unsigned c) {
    return c < kCreatureSlots ? s.slots.children[c] : s.slots.wide.children[c - kCreatureSlots];
}
unsigned creature_slot_number(unsigned c) { return c < kCreatureSlots ? kSlotCreature0 + c : kSlotWideCreature0 + (c - kCreatureSlots); }

PoolSlot& particle_at(GameState& s, unsigned n) {
    return n < kParticleSlots ? s.slots.particle(n) : s.slots.wide.particles[n - kParticleSlots];
}
unsigned particle_slot_number(unsigned n) {
    return n < kParticleSlots ? kSlotPool0 + n : kSlotWideParticle0 + (n - kParticleSlots);
}

PoolSlot& draw_list_at(GameState& s, unsigned n) {
    return n < kDrawListSlots ? s.slots.draw_list(n) : s.slots.wide.draw_list[n - kDrawListSlots];
}
unsigned draw_list_slot_number(unsigned n) {
    return n < kDrawListSlots ? kSlotDrawList0 + n : kSlotWideDrawList0 + (n - kDrawListSlots);
}

PopupSlot& popup_at(GameState& s, unsigned n) {
    return n < kPopupSlots ? s.slots.popups[n] : s.slots.wide.popups[n - kPopupSlots];
}
unsigned popup_slot_number(unsigned n) { return n < kPopupSlots ? kSlotPopup0 + n : kSlotWidePopup0 + (n - kPopupSlots); }

TerrainSlot& terrain_at(GameState& s, unsigned n) {
    return n < kTerrainDrawSlots ? s.slots.terrain[n] : s.slots.wide.terrain[n - kTerrainDrawSlots];
}
unsigned terrain_slot_number(unsigned n) {
    return n < kTerrainDrawSlots ? kSlotTerrain0 + n : kSlotWideTerrain0 + (n - kTerrainDrawSlots);
}

RopeDot& point_at(GameState& s, unsigned n) {
    return n < kRopeDotCount ? s.life.rope_dots[n] : s.life.wide_rope_dots[n - kRopeDotCount];
}

const CreatureSlot& creature_at(const GameState& s, unsigned c) { return creature_at(const_cast<GameState&>(s), c); }
const PoolSlot& draw_list_at(const GameState& s, unsigned n) { return draw_list_at(const_cast<GameState&>(s), n); }
const TerrainSlot& terrain_at(const GameState& s, unsigned n) { return terrain_at(const_cast<GameState&>(s), n); }

unsigned render_count(const GameState& s) {
    if (!s.view.pools_grow()) return kSlotCount;
    // The slots outside the growable roles: 0..10 (weapons, player, trail) and 98..115 (the
    // tree's leaves, the boss parts, the gauge).
    constexpr unsigned kFixedSlots = kSlotCreature0 + (kSlotCount - kSlotL5Mirror0);
    return kFixedSlots + pool_count(s, PoolKind::Creature) + pool_count(s, PoolKind::Particle) + pool_count(s, PoolKind::DrawList) +
           pool_count(s, PoolKind::Popup) + pool_count(s, PoolKind::Terrain);
}

unsigned render_slot(const GameState& s, unsigned index) {
    if (!s.view.pools_grow()) return index;
    if (index < kSlotCreature0) return index;
    index -= kSlotCreature0;
    unsigned n = pool_count(s, PoolKind::Creature);
    if (index < n) return creature_slot_number(index);
    index -= n;
    n = pool_count(s, PoolKind::Particle);
    if (index < n) return particle_slot_number(index);
    index -= n;
    n = pool_count(s, PoolKind::DrawList);
    if (index < n) return draw_list_slot_number(index);
    index -= n;
    n = pool_count(s, PoolKind::Popup);
    if (index < n) return popup_slot_number(index);
    index -= n;
    n = pool_count(s, PoolKind::Terrain);
    if (index < n) return terrain_slot_number(index);
    index -= n;
    return kSlotL5Mirror0 + index;   // 98..115
}

PoolSlot* pool_record(GameState& s, unsigned slot) {
    if (slot >= kSlotPool0 && slot < kSlotPopup0) return &s.slots.pool[slot - kSlotPool0];
    if (slot >= kSlotWideParticle0 && slot < kSlotWideDrawList0) return &s.slots.wide.particles[slot - kSlotWideParticle0];
    if (slot >= kSlotWideDrawList0 && slot < kSlotWidePopup0) return &s.slots.wide.draw_list[slot - kSlotWideDrawList0];
    return nullptr;
}

bool is_draw_list_slot(unsigned slot) {
    return (slot >= kSlotDrawList0 && slot < kSlotPopup0) || (slot >= kSlotWideDrawList0 && slot < kSlotWidePopup0);
}

}  // namespace pre2
