// Objects: UpdateObjects, the child scripts, the pools, culling and timers, the particle spawners
// and DrainPlayerEnergy (recon c/objects.c; entities.md 4..8, 10).
#include "game/objects.hpp"

#include <cstddef>

#include "core/trap.hpp"
#include "game/boss.hpp"
#include "game/effects.hpp"
#include "game/objects_internal.hpp"
#include "game/player.hpp"
#include "game/present.hpp"
#include "game/tables/entities.hpp"
#include "game/tables/math.hpp"

namespace pre2 {
namespace objects_detail {

namespace {

constexpr u16 kScriptJumpMin = 0x8000;      // words >= 8000h (negative) are relative byte jumps
constexpr u16 kScriptDeathMarker = 0x7D00;  // start of an entry's death script
constexpr u16 kScriptSectionMarker = 0x7D01;  // `7D01h, kind` section header
constexpr u16 kChildFrameBase = 0x138;      // script commands are frame - 138h
constexpr u16 kRemapFrameBase = 0x35;       // remap replacements are shown + 35h

}  // namespace

u16 child_script_word(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= tables::kChildScripts.size())
        unreachable_quirk("objects: child script walk left ChildScriptTable (entities.md 5)");
    return tables::kChildScripts[static_cast<std::size_t>(index)];
}

// ComputeBobOffset (cs:6A7D): signed slope offset of `tile` (through TileSolidProps); the phase
// is the child's X low nibble / 3.
u16 compute_bob_offset(Sim& g, unsigned c, u8 tile) {
    const u8 cls = g.st.live.tile_solid_props[tile];
    if (!(cls & 0x30)) return sx8(cls);
    const u8 q = static_cast<u8>((child_slot(g, c).x & 0x0F) / 3);
    if (cls & 0x10) return sx8(static_cast<u8>(q + (cls & 0x0F)));
    return sx8(static_cast<u8>(neg8(q) + (cls & 0x0F)));
}

// ScriptStepBack (cs:8048): the script index moves back to the previous jump word.
void script_step_back(Sim& g, unsigned c) {
    ChildSlot& ch = child_slot(g, c);
    int i = ch.script.index;
    do {
        --i;
    } while (s16(child_script_word(i)) >= 0);
    ch.script.index = static_cast<u16>(i);
}

// ScriptStepForward (cs:8058): the script index moves past the next jump word.
void script_step_forward(Sim& g, unsigned c) {
    ChildSlot& ch = child_slot(g, c);
    int i = ch.script.index;
    while (s16(child_script_word(i)) >= 0) ++i;
    ++i;
    ch.script.index = static_cast<u16>(i);
}

// AllocChildRecord (cs:806C): the lowest free child slot. Returns the CF (true = all 12 in use;
// `child` = kNoChild, the original's DI = 50A8h, which every caller discards). The slot's other
// fields (blink included) keep their stale values (STATE_MAP "Stale fields on allocation").
// Widescreen simulation (c/objects.c AllocChildRecord, PRE2_POOL_CHILD): the same lowest-free
// search over the current capacity; a full pool doubles once (up to 128) and the search goes on
// in the new records; at the maximum the allocation fails like the original's full pool.
bool alloc_child_record(Sim& g, unsigned& child) {
    GameState& s = g.st;
    const unsigned count = pool_count(s, PoolKind::Child);
    unsigned from = 0;
    unsigned to = count;
    for (int pass = 0; pass < 2; ++pass) {
        for (unsigned c = from; c < to; ++c) {
            if (child_slot(g, c).frame == kSlotFree) {
                if (s.view.variant) pool_note_use(s, PoolKind::Child, c);
                bump_slot_generation(g, child_render_slot(c));
                child = c;
                return false;
            }
        }
        if (pass != 0 || !pool_grow(s, PoolKind::Child)) break;
        from = count;
        to = pool_count(s, PoolKind::Child);
    }
    child = kNoChild;
    return true;
}

// AllocDebrisRecord (cs:8014): the first free chain dot, or nullptr when all 20 are taken.
// deviation (DEVIATIONS.md "Rope overflow", unresolved.md R1): the original scan has no bound.
// A 7th rope in one frame walks on in 6-byte steps to the first FFFFh word, which lies in the
// level's TileForegroundGraphic table (ds:816Ah or 8170h in the shipped levels), and leaves its
// dot there: never plotted, never freed before ResetLevelState. Once that table's free
// positions are used up (39 to 83 of them) the scan reaches the cave triggers and the entity
// list. Here a dot past the pool is dropped and the level data is left alone; nothing in the
// simulation reads the dropped dots or the foreground table.
// Widescreen simulation (c/objects.c AllocDebrisRecord, PRE2_POOL_POINT): the first free point
// of the current capacity, one doubling (up to 256) when they are all taken, else nullptr (the
// bounded exhaustion; SpawnDebrisLine leaves the rest of its line absent).
ChainDot* alloc_debris_record(Sim& g) {
    GameState& s = g.st;
    if (s.view.variant) {
        const unsigned count = pool_count(s, PoolKind::Point);
        for (unsigned i = 0; i < count; ++i) {
            if (point_at(s, i).x == kChainDotFree) {
                pool_note_use(s, PoolKind::Point, i);
                return &point_at(s, i);
            }
        }
        if (pool_grow(s, PoolKind::Point)) {
            for (unsigned i = count; i < pool_count(s, PoolKind::Point); ++i) {
                if (point_at(s, i).x == kChainDotFree) {
                    pool_note_use(s, PoolKind::Point, i);
                    return &point_at(s, i);
                }
            }
        }
        return nullptr;
    }
    for (ChainDot& d : s.life.chain_dots)
        if (d.x == kChainDotFree) return &d;
    return nullptr;
}

// IsInCameraWindow (cs:8022): CF = true when the world point is outside the tile window
// [-2, 16h] x [-2, 0Dh] around CameraCol / CameraRow (signed).
// Widescreen simulation (c/objects.c IsInCameraWindow): the window is the view's columns and
// rows with the same margin of 2 ([-2, cols + 2] x [-2, rows + 2], which is 16h x 0Dh at 320),
// and the point must lie in the region's columns (pre2_view_candidate).
bool is_in_camera_window(Sim& g, u16 x, u16 y) {
    const ViewState& v = g.st.view;
    const int max_col = v.variant ? v.geo.cols + 2 : 0x16;
    const int max_row = v.variant ? v.geo.rows + 2 : 0x0D;
    const u16 col = static_cast<u16>(sar16(x, 4) - g.st.camera.camera_col);
    if (s16(col) < -2 || s16(col) > max_col) return true;
    const u16 row = static_cast<u16>(sar16(y, 4) - g.st.camera.camera_row);
    if (s16(row) < -2 || s16(row) > max_row) return true;
    if (v.variant && !view_candidate(g, x, y)) return true;
    return false;
}

// TickEntityTimer (cs:8001): owner timer +1 saturating; CF = true while (timer >> 2) < period.
bool tick_entity_timer(assets::Entity& owner) {
    const u8 t = sat_inc8(owner.timer);
    owner.timer = t;
    return static_cast<u8>(t >> 2) < owner.period;
}

// ChildDeath (loc_7CFF): owner timer 0, the child freed, owner busy cleared, the owner retired
// unless it has the keep flag.
void child_death(Sim& g, unsigned c) {
    ChildSlot& ch = child_slot(g, c);
    assets::Entity& owner = entity_at(g, ch.owner);
    owner.timer = 0;
    ch.frame = kSlotFree;
    bump_slot_generation(g, child_render_slot(c));
    owner.flags = static_cast<u8>(owner.flags & 0xFB);
    if (!(owner.flags & assets::kEntKeep)) owner.sprite = assets::kEntityRetired;
}

// ChildFallOrDie (loc_7CDA): state FFh: death without the fall flag, or once the child is below
// the player (unless drawn); otherwise the knockback fall (YVel += 0Fh while below F0h).
void child_fall_or_die(Sim& g, unsigned c) {
    ChildSlot& ch = child_slot(g, c);
    if (ch.state != kChildDying) return;
    const assets::Entity& owner = entity_at(g, ch.owner);
    if (!(owner.flags & assets::kEntFall)) {
        child_death(g, c);
        return;
    }
    if (!(ch.flags() & kFlagsDrawn)) {
        if (s16(g.st.slots.player.y) < s16(ch.y)) {
            child_death(g, c);
            return;
        }
    }
    if (!(s16(ch.vel_y) >= s16(0xF0))) ch.vel_y = static_cast<u16>(ch.vel_y + 0x0F);
}

// CullChildAt (cs:8089): (x, y) is the tested point. Skipped in state FFh or when drawn last
// frame. Far (|dX| > 140h or |dY| > 12Ch, unsigned after abs): state >= 0Ah dies, a lower state
// is freed with the owner's busy flag and timer cleared.
void cull_child_at(Sim& g, unsigned c, u16 x, u16 y) {
    ChildSlot& ch = child_slot(g, c);
    assets::Entity& owner = entity_at(g, ch.owner);
    if (ch.state == kChildDying) return;
    if (ch.flags() & kFlagsDrawn) return;
    // c/objects.c CullChildAt: the horizontal retire distance is the view width (140h at 320);
    // the vertical one stays 12Ch (the view height does not change).
    const u16 retire_x = g.st.view.variant ? g.st.view.geo.width_px : static_cast<u16>(0x140);
    if (abs16(static_cast<u16>(x - g.st.slots.player.x)) <= retire_x) {
        if (abs16(static_cast<u16>(y - g.st.slots.player.y)) <= 0x12C) return;
    }
    if (ch.state >= kChildCommitted) {
        child_death(g, c);
        return;
    }
    ch.frame = kSlotFree;
    bump_slot_generation(g, child_render_slot(c));
    owner.flags = static_cast<u8>(owner.flags & 0xFB);
    owner.timer = 0;
}

// CullChildFarFromPlayer (cs:8084): CullChildAt at the child's own position.
void cull_child_far_from_player(Sim& g, unsigned c) {
    const ChildSlot& ch = child_slot(g, c);
    cull_child_at(g, c, ch.x, ch.y);
}

// SpawnDebrisLine (cs:7FD9): three chain dots at the owner's X and Y - 18h, angle `angle`,
// distances step, 2 step, 3 step with step = dl sar 2.
void spawn_debris_line(Sim& g, const assets::Entity& owner, u8 angle, u8 dl) {
    const u8 step = sar8(dl, 2);
    u8 distance = step;
    for (int i = 0; i < 3; ++i) {
        ChainDot* d = alloc_debris_record(g);
        // c/objects.c SpawnDebrisLine: the widescreen simulation's exhausted point pool leaves
        // the rest of the line absent.
        if (d == nullptr && g.st.view.variant) return;
        if (d != nullptr) {
            d->x = owner.x;
            d->y = static_cast<u16>(owner.y - 0x18);
            d->angle = angle;
            d->distance = distance;
        }
        distance = static_cast<u8>(distance + step);
    }
}

// SetChildOrbitPosition (cs:7B53): the child at the owner anchor plus (sin, cos)(angle) sar 2
// times the radius (signed byte multiply) sar 4; then the rope (SpawnDebrisLine).
void set_child_orbit_position(Sim& g, unsigned c) {
    ChildSlot& ch = child_slot(g, c);
    const assets::Entity& owner = entity_at(g, ch.owner);
    const auto& p = std::get<assets::KindOrbit>(owner.params);
    const u8 a = p.angle;
    const u8 radius = p.radius;
    u8 s = sar8(static_cast<u8>(tables::kSineTable[a]), 2);
    u16 prod = static_cast<u16>(s8(s) * s8(radius));
    ch.x = static_cast<u16>(sar16(prod, 4) + owner.x);
    s = sar8(static_cast<u8>(tables::kCosineTable[a]), 2);
    prod = static_cast<u16>(s8(s) * s8(radius));
    ch.y = static_cast<u16>(sar16(prod, 4) + owner.y);
    spawn_debris_line(g, owner, p.angle, p.radius);
}

// SetChildDirToPlayer (cs:7A50): XVel = +1 when the child is at or left of the player, else -1.
void set_child_dir_to_player(Sim& g, unsigned c) {
    ChildSlot& ch = child_slot(g, c);
    u16 v = 1;
    if (s16(ch.x) > s16(g.st.slots.player.x)) v = neg16(v);
    ch.vel_x = v;
}

// DeadStcReturn (cs:81B0): a bare STC that nothing calls.
[[maybe_unused]] static bool dead_stc_return(Sim&) { return true; }

}  // namespace objects_detail

using namespace objects_detail;

// SkipScriptToMarker (cs:80CB): the child's script index moves past the next 7D00h word.
void skip_script_to_marker(Sim& g, unsigned child) {
    ChildSlot& ch = child_slot(g, child);
    int i = ch.script.index;
    do {
        ++i;
    } while (child_script_word(i) != kScriptDeathMarker);
    ++i;
    ch.script.index = static_cast<u16>(i);
}

// DrainPlayerEnergy (cs:824D): EnergyPieces -1; on wrap 5 and Energy -1 (negative: respawn
// request); then one burst particle at the player.
void drain_player_energy(Sim& g) {
    const u8 pieces = static_cast<u8>(g.st.per_life.energy_pieces - 1);
    g.st.per_life.energy_pieces = pieces;
    if (pieces & 0x80) {
        g.st.per_life.energy_pieces = 5;
        const u8 e = static_cast<u8>(g.st.life.energy - 1);
        g.st.life.energy = e;
        if (e & 0x80) trigger_player_respawn_core(g);
    }
    g.st.scratch.effect_origin_x = g.st.slots.player.x;
    g.st.scratch.effect_origin_y = static_cast<u16>(g.st.slots.player.y - 0x30);
    u16 vel_x = 0x30;
    if (g.st.per_life.energy_pieces & 1) vel_x = neg16(vel_x);
    g.st.scratch.effect_frame = 0x2046;
    spawn_effect_burst(g, vel_x, 0xFF80, 1);
}

namespace {

// The first free burst-particle slot (23..54), or pool_count when the pool is full.
// Widescreen simulation (c/objects.c SpawnDriftParticle / SpawnFallingParticle): a full pool
// doubles once and hands out its first new record.
unsigned first_free_particle(Sim& g) {
    GameState& s = g.st;
    const unsigned count = pool_count(s, PoolKind::Particle);
    unsigned n = 0;
    for (; n < count; ++n)
        if (particle_at(s, n).frame == kSlotFree) break;
    if (n == count && pool_grow(s, PoolKind::Particle)) n = count;
    if (n < pool_count(s, PoolKind::Particle) && s.view.variant) pool_note_use(s, PoolKind::Particle, n);
    return n;
}

}  // namespace

// SpawnDriftParticle (cs:6CA7): frame 1CAh at (C8h, 58h), life 84h, no link,
// vel_x = -8 * (NextWindRandom & 0Fh), vel_y 0. Pool full: nothing.
void spawn_drift_particle(Sim& g) {
    const unsigned n = first_free_particle(g);
    if (n >= pool_count(g.st, PoolKind::Particle)) return;
    PoolSlot& p = particle_at(g.st, n);
    p.frame = 0x1CA;
    bump_slot_generation(g, particle_slot_number(n));
    p.x = 0xC8;
    p.y = 0x58;
    p.blink = 0;
    p.life = 0x84;
    p.link = SourceRef{SourceRef::kNone};
    const u16 r = static_cast<u16>(next_wind_random(g) & 0x0F);
    p.vel_x = neg16(static_cast<u16>(r << 3));
    p.vel_y = 0;
}

// SpawnFallingParticle (cs:6CF1): frame 1CBh at ((NextWindRandom & 7Fh) - 10h, 0), life 42h,
// no link, velocities 0. Pool full: nothing.
void spawn_falling_particle(Sim& g) {
    const unsigned n = first_free_particle(g);
    if (n >= pool_count(g.st, PoolKind::Particle)) return;
    PoolSlot& p = particle_at(g.st, n);
    p.frame = 0x1CB;
    bump_slot_generation(g, particle_slot_number(n));
    p.x = static_cast<u16>((next_wind_random(g) & 0x7F) - 0x10);
    p.y = 0;
    p.blink = 0;
    p.life = 0x42;
    p.link = SourceRef{SourceRef::kNone};
    p.vel_x = 0;
    p.vel_y = 0;
}

namespace {

// UpdateObjects child step: motion, terrain, the script step with the transform remap, the
// frame word, then the handler of the owner's kind.
void update_child_slot(Sim& g, unsigned c) {
    ChildSlot& ch = child_slot(g, c);
    ch.y = static_cast<u16>(ch.y + sar16(ch.vel_y, 4));
    if (ch.vel_x != 0xFFFF) ch.x = static_cast<u16>(ch.x + sar16(ch.vel_x, 4));

    if (owner_of(g, c).flags & assets::kEntTerrain) update_object_terrain(g, c);

    // Script: negative words are relative byte jumps; the first word >= 0 is the frame command.
    int bx = ch.script.index;
    u16 dx;
    for (;;) {
        dx = child_script_word(bx);
        if (dx < kScriptJumpMin) break;
        bx += s16(dx) / 2;
    }
    const u16 transform = g.st.per_life.enemy_transform_timer;
    g.st.scratch.script_frame_flags = static_cast<u8>(((dx >> 8) & 0xE0) | lo8(transform));
    dx = static_cast<u16>(dx + kChildFrameBase);
    bool advance = false;
    if (transform == 0) {
        advance = true;
    } else {
        if (transform == 7) g.st.per_life.shake_magnitude = 9;
        dx &= kFrameNumberMask;
        // The ranges ascend; the terminator's low word FFFFh is above every frame, so running off
        // the 16 ranges is the "not remapped" exit.
        advance = true;
        for (const tables::FrameRemapRange& r : tables::kChildFrameRemapTable) {
            if (dx < r.low) break;
            if (dx <= r.high) {
                dx = static_cast<u16>(r.replacement + kRemapFrameBase);
                advance = false;
                break;
            }
        }
    }
    if (advance) {
        ++bx;
        ch.script.index = static_cast<u16>(bx);
    }
    dx &= kFrameNumberMask;
    dx = static_cast<u16>(dx | ((ch.facing() & 0x80) << 8));
    ch.frame = static_cast<u16>((ch.frame & 0x6000) | dx);

    // The table index is the byte (kind << 1): kinds 80h..FFh index like kind & 7Fh.
    const unsigned k = owner_of(g, c).kind & assets::kEntityKindMask;
    if (k >= tables::kChildHandlerTable.size())
        unreachable_quirk("objects: child of an entity kind above 12 (ChildHandlerTable overrun, entities.md 5)");
    // The original's push es / pop es around the call undoes the ES = LevelSegment the walker
    // probe leaves: no effect.
    run_child_handler(g, tables::kChildHandlerTable[k], c);
}

// The script of a child just spawned by entity `e` (UpdateObjects, after a spawner's CF = 0):
// the `7D01h, kind & 7Fh` section searched from kChildScriptSearchStart, then the first word
// equal to sprite - 138h.
// quirk: both searches are unbounded and the first match wins (entities.md 5). Leaving the
// heap is the original's scan through foreign DATA (the recon's runaway status): trapped by
// child_script_word.
void set_spawned_child_script(Sim& g, const assets::Entity& e) {
    const u16 key = static_cast<u16>(e.sprite - kChildFrameBase);
    const u16 kind = e.kind & assets::kEntityKindMask;
    int i = tables::kChildScriptSearchStart.index;
    while (!(child_script_word(i) == kScriptSectionMarker && child_script_word(i + 1) == kind)) ++i;
    i += 2;
    while (child_script_word(i) != key) ++i;
    child_slot(g, g.st.scratch.last_spawned_child).script.index = static_cast<u16>(i);
}

}  // namespace

// UpdateObjects (cs:6822): the boss / level-5 / level-9 hooks, the 12 child slots in ascending
// order, then the entity list in list order up to the end stride.
void update_objects(Sim& g) {
    if (g.st.live.boss.boss_state != assets::kBossInactive) update_boss_fight(g);
    if (g.st.game.current_level == 5 && (g.st.live.header.level_flags & 0xFE) == 0 &&
        g.st.level5.level5_phase != 3)
        update_level5_sequence(g);
    if (g.st.game.current_level == 9) run_level9_script(g);

    // c/objects.c UpdateObjects: the child pool's current capacity (12 in the classic game);
    // a record grown during the walk is visited in the same pass, as the recon's loop does.
    for (unsigned c = 0; c < pool_count(g.st, PoolKind::Child); ++c) {
        if (child_slot(g, c).frame == kSlotFree) continue;
        update_child_slot(g, c);
    }

    assets::EntityList& list = g.st.live.entities;
    for (u16 i = 0; i < list.count; ++i) {
        assets::Entity& e = list.records[i];
        const u8 stride = e.stride;
        if (stride >= assets::kEntityEndStride) break;   // the loader ends the list here already
        if (e.sprite != assets::kEntityRetired && !(e.flags & assets::kEntBusy) &&
            (g.st.game.expert_mode == 1 || !(e.kind & assets::kEntityExpertOnly))) {
            const unsigned k = e.kind & assets::kEntityKindMask;
            if (k >= tables::kEntityHandlerTable.size())
                unreachable_quirk("objects: entity kind above 12 (EntityHandlerTable overrun, entities.md 5)");
            if (!run_entity_handler(g, tables::kEntityHandlerTable[k], EntityRef{i})) set_spawned_child_script(g, e);
        }
        // quirk: a stride of 0 makes the original process this record forever (entities.md 3).
        if (stride == 0) unreachable_quirk("objects: entity stride 0 (endless entity walk, entities.md 3)");
    }
}

}  // namespace pre2
