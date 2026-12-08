// Terrain entities: UpdateTerrainEntities (MODULE3 cs:4907) with its falling (loc_492D) and
// directional (loc_49F3) parts, and TryLandOnTerrainEntity (cs:4B05) of c/level.c.
// entities.md 11, physics-and-collision.md.
#include <variant>

#include "core/trap.hpp"
#include "game/effects.hpp"
#include "game/level.hpp"
#include "game/level_internal.hpp"
#include "game/player.hpp"
#include "game/pools.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {
namespace {

// loc_492D..loc_49EA: falling platform (flags low nibble 8). The rest Y is kept in +2; the
// displacement is taken off at entry and added back at the end.
void terrain_falling(Sim& g, assets::TerrainEntity& e, assets::TerrainFalling& f) {
    GameState& s = g.st;
    s.per_life.platform_delta_x = 0;
    e.y = w16(e.y - f.displacement);
    if (f.state == 0) {
        u16 ax = w16(f.displacement - 8);
        if (s16(f.displacement) < 8) {   // sub ax, 8 / jge: signed
            ax = 0;
            f.fall_speed = 0;
        }
        f.displacement = ax;
        if ((e.flags & assets::kTerrainRidden) != 0) {
            bool stay = false;
            if (f.fall_speed == 0) {
                f.delay = b8(f.delay - 1);
                stay = f.delay != 0;
            }
            if (!stay) {
                f.state = 1;
                f.fall_speed = 0;
            }
        }
    } else if (f.state == 1) {
        const u16 ax = f.fall_speed;
        if (ax < 0xC0) f.fall_speed = b8(f.fall_speed + 8);
        // quirk: states 0 and 2 leave PlatformDeltaY stale (entities.md 11).
        const u16 d = sar16(ax, 4);
        s.per_life.platform_delta_y = d;
        f.displacement = w16(f.displacement + d);
        const u16 col = sar16(e.x, 4);
        const u16 row = sar16(w16(e.y + f.displacement), 4);
        const u16 lim = w16(s.level.map_rows - 1);
        bool hit = false;
        if (row <= lim) {   // sub ax, dx / jae: inside the map
            const u8 tile = s.level.map[make16(lo8(col), lo8(row))];
            const u8 gt = s.level.tables.ground_type_table[tile];
            hit = gt != 0 && gt != 6;
        } else {
            hit = neg16(w16(lim - row)) >= 3;   // 3 rows below the map
        }
        if (hit) {
            f.state = 2;
            f.delay = 0x16;
        }
    } else if (f.state == 2) {
        if ((e.flags & assets::kTerrainRidden) == 0) {
            f.delay = b8(f.delay - 1);
            if (f.delay == 0) {
                f.state = 0;
                f.delay = f.reload;
            }
        }
    }
    e.y = w16(e.y + f.displacement);
}

// loc_49F3..loc_4A8B: directional platform (direction = flags & 7).
void terrain_directional(Sim& g, assets::TerrainEntity& e, assets::TerrainDirectional& d) {
    GameState& s = g.st;
    s.per_life.platform_delta_x = 0;
    s.per_life.platform_delta_y = 0;
    if (d.cur_speed == 0 && s8(d.target_speed()) >= 0 && (e.flags & 0xC0) == 0) return;
    u8 al = d.cur_speed;
    if (d.target_speed() != al) {
        const u8 step = s8(d.target_speed()) >= s8(al) ? 0x01 : 0xFF;
        al = b8(al + step);
        d.cur_speed = al;
    }
    u8 ah = al;
    const u8 dir = e.flags & 7;
    if (dir == 0) {
        al = 0;
        ah = neg8(ah);
    }
    if (dir == 1) ah = neg8(ah);
    if (dir == 2) ah = 0;
    if (dir != 3) {   // loc_4A3C: direction 3 skips the remaining sign handlers
        if (dir == 4) al = 0;
        if (dir == 5) al = neg8(al);
        if (dir == 6) {
            al = neg8(al);
            ah = 0;
        }
        if (dir == 7) {
            al = neg8(al);
            ah = neg8(ah);
        }
    }
    const u16 dxv = sx8(al);
    s.per_life.platform_delta_x = dxv;
    e.x = w16(e.x + dxv);
    const u16 dyv = sx8(ah);
    s.per_life.platform_delta_y = dyv;
    e.y = w16(e.y + dyv);
    if (d.target_speed() == d.cur_speed) {
        u16 ax = w16(d.counter + 1);
        if (d.period == ax) {
            d.target = neg16(d.target);   // neg word [si+7]: reverse
            ax = 0;
        }
        d.counter = ax;
    }
}

// TryLandOnTerrainEntity (MODULE3 cs:4B05): lands the player on terrain slot `slot`. Returns the
// CF (true = landed).
bool try_land_on_terrain_entity(Sim& g, unsigned slot) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    const SlotHeader& t = s.slots.header(slot);
    if (s.per_life.player_on_platform != 0) return false;
    if (s16(t.y) <= s16(p.y)) return false;
    const u16 saved_y = p.y;
    const u16 pdy = s.per_life.platform_delta_y;
    if (s16(pdy) >= 0) p.y = w16(p.y + pdy);
    const u16 saved_frame = p.frame;
    p.frame = 7;
    const bool overlap = test_hitbox_overlap(g, kSlotPlayer, slot);
    p.frame = saved_frame;
    p.y = saved_y;
    if (!overlap) return false;
    s.per_life.player_on_platform = 1;
    p.motion_shift = 0;
    p.x = w16(p.x + s.per_life.platform_delta_x);
    finish_player_landing(g);
    const u16 frame = t.frame & kFrameNumberMask;   // and bh, 1Fh
    if (frame >= tables::kFrameMetrics.size()) unreachable_quirk("TryLandOnTerrainEntity: frame past FrameHeights");
    const u16 top = w16(t.y - tables::kFrameMetrics[frame].height);
    if (s16(p.y) > s16(top)) {
        p.y = w16(top + 1);
        p.vel_y = 1;
    } else {
        p.vel_y = w16(s.per_life.platform_delta_y << 4);
    }
    return true;
}

}  // namespace

// UpdateTerrainEntities (MODULE3 cs:4907).
void update_terrain_entities(Sim& g) {
    GameState& s = g.st;
    unsigned used = 0;     // render slots written from 91 (the original's di; bx = 7 - used)
    const bool variant = s.view.variant;
    const ViewGeometry& view = s.view.geo;
    s.per_life.player_on_platform = 0;
    for (u16 k = 0; k < assets::kTerrainEntityCount; ++k) {
        assets::TerrainEntity& e = s.live.terrain_entities[k];
        if (e.sprite == assets::kTerrainFree) continue;
        if (e.falling()) {
            auto* f = std::get_if<assets::TerrainFalling>(&e.motion);
            if (f == nullptr) unreachable_quirk("UpdateTerrainEntities: falling record without falling parameters");
            terrain_falling(g, e, *f);
        } else {
            auto* d = std::get_if<assets::TerrainDirectional>(&e.motion);
            if (d == nullptr) unreachable_quirk("UpdateTerrainEntities: directional record without its parameters");
            terrain_directional(g, e, *d);
        }
        // A pixel window: the camera's pixel X (the modern camera's fine X included).
        const i16 rx = s16(w16(e.x - camera_px_x(s)));
        // c/level.c UpdateTerrainEntities: the projection window is the view plus 20h on each
        // side (160h x D0h classic); the widescreen simulation also keeps to the region's columns,
        // with the same 20h pixels beyond them (view_terrain_candidate), and writes its own
        // terrain pool (16 records: every source fits).
        if (rx >= static_cast<int>(view.width_px) + 0x20 || rx <= -0x20) continue;
        if (variant && !view_terrain_candidate(g, e.x)) continue;
        // quirk: more than 7 visible records go on into slots 98.. (STATE_MAP "Terrain overflow").
        const unsigned slot = variant ? terrain_slot_number(used) : kSlotTerrain0 + used;
        SlotHeader& h = s.slots.header(slot);
        h.x = e.x;   // X is written before the Y test
        const i16 ry = s16(w16(e.y - w16(s.camera.camera_row << 4)));
        if (ry >= static_cast<int>(view.height_px) + 0x20 || ry <= -0x20) continue;
        if (variant) pool_note_use(s, PoolKind::Terrain, used);
        const bool fresh = h.is_free() && e.sprite != kSlotFree;
        bool new_owner = false;
        if (variant) {
            TerrainSlot& ts = terrain_at(s, used);
            new_owner = !(ts.link == TerrainRef{k});
            ts.link = TerrainRef{k};
        } else if (used < kTerrainSlots) {
            TerrainSlot& ts = s.slots.terrain[used];
            new_owner = used < kTerrainDrawSlots && !(ts.link == TerrainRef{k});
            ts.link = TerrainRef{k};
        }
        h.y = e.y;
        h.frame = e.sprite;
        if (fresh || new_owner) bump_slot_generation(g, slot);   // identity rules (a), (c)
        if (s16(s.slots.player.vel_y) > -0x10) {
            e.flags = b8(e.flags | assets::kTerrainRidden);
            if (try_land_on_terrain_entity(g, slot)) {
                ++used;
                continue;
            }
        }
        e.flags = b8(e.flags & ~assets::kTerrainRidden);
        h.y = w16(h.y - 2);
        ++used;
    }
    if (variant) {
        // c/level.c (variant): all sixteen sources fit; the unused records are freed, no
        // decrement-from-zero terminator quirk.
        for (; used < pool_count(s, PoolKind::Terrain); ++used) {
            SlotHeader& h = s.slots.header(terrain_slot_number(used));
            if (!h.is_free()) bump_slot_generation(g, terrain_slot_number(used));
            h.frame = kSlotFree;
        }
        return;
    }
    // loc_4AF9: FFFFh terminators while --bx != 0, bx = 7 - used. quirk: with 7 or more visible
    // records bx starts at 0 or below and the loop writes FFFFh every 12h bytes across DATA
    // (R2, entities.md 11): not reproducible.
    if (used >= kTerrainDrawSlots) unreachable_quirk("UpdateTerrainEntities: 7 or more visible terrain entities (R2 terminator wipe)");
    for (unsigned slot = kSlotTerrain0 + used; slot < kSlotTerrain0 + kTerrainDrawSlots; ++slot) {
        SlotHeader& h = s.slots.header(slot);
        if (!h.is_free()) bump_slot_generation(g, slot);   // identity rule (b)
        h.frame = kSlotFree;
    }
}

}  // namespace pre2
