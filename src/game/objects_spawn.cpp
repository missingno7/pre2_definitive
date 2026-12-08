// Objects: the entity spawn handlers of EntityHandlerTable (recon c/objects.c cs:7D1B..7F6C;
// entities.md 3, enemies.md). Each returns the CF: true = nothing spawned.
#include <variant>

#include "core/trap.hpp"
#include "game/objects_internal.hpp"
#include "game/present.hpp"
#include "game/tables/entities.hpp"

namespace pre2 {
namespace objects_detail {

namespace {

// The tile-box test of kinds 0 and 10: the player tile inside [box_col, box_col + box_cols] x
// [box_row, box_row + box_rows] (unsigned byte compares).
bool player_outside_tile_box(Sim& g, const assets::Entity& e) {
    const u8 px = lo8(sar16(g.st.slots.player.x, 4));
    const u8 tx = e.box_col();
    if (px < tx) return true;
    if (e.box_cols() < static_cast<u8>(px - tx)) return true;
    const u8 py = lo8(sar16(g.st.slots.player.y, 4));
    const u8 ty = e.box_row();
    if (py < ty) return true;
    if (e.box_rows() < static_cast<u8>(py - ty)) return true;
    return false;
}

// Shared spawn tail (cs:7F31): AllocChildRecord, then the child copies the entity (X, Y, frame =
// sprite, owner, hit points); entity flags = 17h.
bool spawn_child_at_owner(Sim& g, EntityRef ref) {
    unsigned c;
    if (alloc_child_record(g, c)) return true;
    assets::Entity& e = entity_at(g, ref);
    ChildSlot& ch = child_slot(g, c);
    ch.hit_counter = 0;
    g.st.scratch.last_spawned_child = static_cast<u8>(c);
    ch.x = e.x;
    ch.y = e.y;
    ch.frame = e.sprite;
    ch.owner = ref;
    e.flags = 0x17;
    ch.vel_x = 0;
    ch.vel_y = 0;
    ch.state = 0;
    ch.hit_points = e.hp;
    return false;
}

// Entity kind 1 (cs:7F26): spawn when the entity point is in the camera window.
bool spawn_child_when_visible(Sim& g, EntityRef ref) {
    const assets::Entity& e = entity_at(g, ref);
    if (is_in_camera_window(g, e.x, e.y)) return true;
    return spawn_child_at_owner(g, ref);
}

// Entity kind 0 (cs:7F6C): with the player in the tile box, a child C0h to alternating sides of
// the player, B0h above.
bool spawn_drop_over_player(Sim& g, EntityRef ref) {
    assets::Entity& e = entity_at(g, ref);
    if (player_outside_tile_box(g, e)) return true;
    unsigned c;
    if (alloc_child_record(g, c)) return true;
    ChildSlot& ch = child_slot(g, c);
    ch.hit_counter = 0;
    g.st.scratch.last_spawned_child = static_cast<u8>(c);
    // c/objects.c SpawnDropOverPlayer: C0h (half the 320 view + 20h) to the side and B0h (the
    // view height) above; the widescreen simulation uses its half width + 20h and its height.
    const ViewState& v = g.st.view;
    u16 dx = v.variant ? static_cast<u16>(v.geo.width_px / 2 + 32) : static_cast<u16>(0xC0);
    const u8 toggle = static_cast<u8>(g.st.per_life.spawn_side_toggle ^ 1);
    g.st.per_life.spawn_side_toggle = toggle;
    if (toggle != 0) dx = neg16(dx);
    ch.x = static_cast<u16>(g.st.slots.player.x + dx);
    ch.y = static_cast<u16>(g.st.slots.player.y - (v.variant ? v.geo.height_px : static_cast<u16>(0xB0)));
    ch.frame = e.sprite;
    ch.owner = ref;
    e.flags = 7;
    ch.state = 0;
    ch.vel_y = 0;
    ch.vel_x = 0;
    ch.hit_points = e.hp;
    return false;
}

// Entity kind 2 (cs:7EE2): a child at the entity point when that point is in the window.
bool spawn_fixed_child(Sim& g, EntityRef ref) {
    assets::Entity& e = entity_at(g, ref);
    if (is_in_camera_window(g, e.x, e.y)) return true;
    unsigned c;
    if (alloc_child_record(g, c)) return true;
    ChildSlot& ch = child_slot(g, c);
    ch.hit_counter = 0;
    g.st.scratch.last_spawned_child = static_cast<u8>(c);
    ch.x = e.x;
    ch.y = e.y;
    ch.frame = e.sprite;
    ch.owner = ref;
    e.flags = 5;
    ch.vel_x = 0;
    ch.vel_y = 0;
    ch.state = 0;
    ch.hit_points = e.hp;
    return false;
}

// Entity kind 3 (cs:7ED8): visible spawn, then entity flags = 37h.
bool spawn_child_latch_state37(Sim& g, EntityRef ref) {
    const bool cf = spawn_child_when_visible(g, ref);
    if (!cf) entity_at(g, ref).flags = 0x37;
    return cf;
}

// Entity kind 4 (cs:7EBF): visible spawn, then flags 5 and the orbit angle and rate 0.
bool spawn_child_reset_counters(Sim& g, EntityRef ref) {
    if (spawn_child_when_visible(g, ref)) return true;
    assets::Entity& e = entity_at(g, ref);
    e.flags = 5;
    auto& p = std::get<assets::KindOrbit>(e.params);
    p.angle = 0;
    p.rate = 0;
    return false;
}

// Entity kinds 5..8 (cs:7EB5): visible spawn, then flags = 5.
bool spawn_child_latched(Sim& g, EntityRef ref) {
    const bool cf = spawn_child_when_visible(g, ref);
    if (!cf) entity_at(g, ref).flags = 5;
    return cf;
}

// Entity kind 9 (cs:7E97): patrol speed 0 (on every call); visible spawn; flags = the flags
// before the spawn | 5, | 80h on level 6.
bool spawn_child_with_flags(Sim& g, EntityRef ref) {
    assets::Entity& e = entity_at(g, ref);
    std::get<assets::KindPatrol>(e.params).speed = 0;
    u8 al = e.flags;
    if (spawn_child_when_visible(g, ref)) return true;
    al = static_cast<u8>(al | 5);
    if (g.st.game.current_level == 6) al = static_cast<u8>(al | 0x80);
    e.flags = al;
    return false;
}

// Entity kind 10 (cs:7D9B): with the player in the tile box and the period elapsed, a child at
// PlayerX + the next PlayerBoxSpawnOffsets entry, on the first ground cell with two clear cells
// above, searched upward from 4 rows below the player (10 rows at most, not above row 3).
// Level 5 blocks it while shaking or in phase 3.
bool spawn_child_on_player_box(Sim& g, EntityRef ref) {
    if (g.st.game.current_level == 5) {
        if (g.st.per_life.shake_magnitude != 0) return true;
        if (g.st.level5.level5_phase == 3) return true;
    }
    assets::Entity& e = entity_at(g, ref);
    e.timer = sat_inc8(e.timer);
    if (e.period > static_cast<u8>(e.timer >> 2)) return true;
    if (player_outside_tile_box(g, e)) return true;
    unsigned c;
    if (alloc_child_record(g, c)) return true;
    ChildSlot& ch = child_slot(g, c);
    ch.hit_counter = 0;
    g.st.scratch.last_spawned_child = static_cast<u8>(c);
    const u8 idx = g.st.level.player_box_spawn_index;
    const u16 px = g.st.slots.player.x;
    const u16 x = static_cast<u16>(px + static_cast<u16>(tables::kPlayerBoxSpawnOffsets[idx & 7]));
    g.st.level.player_box_spawn_index = static_cast<u8>((idx + 1) & 7);
    ch.x = x;
    ch.vel_x = (s16(px) >= s16(x)) ? u16{0} : u16{0xFFFF};
    // The ground search leaves ES = LevelSegment; UpdateObjects' push es / pop es restores it.
    const auto ground = [&g](u16 cell) { return g.st.level.tables.ground_type_table[g.st.level.map[cell]]; };
    u16 bp = static_cast<u16>(((lo8(sar16(g.st.slots.player.y, 4)) + 4) << 8) | lo8(sar16(x, 4)));
    const u16 limit = static_cast<u16>(g.st.level.map_rows << 8);
    bool found = false;
    for (int ah = 10; ah > 0; --ah) {
        if (bp < limit) {
            if (ground(bp) != 0 && ground(static_cast<u16>(bp - 0x100)) == 0 &&
                ground(static_cast<u16>(bp - 0x200)) == 0)
                found = true;
        }
        if (found) break;
        bp = static_cast<u16>(bp - 0x100);
        if (s16(bp) < 0x300) break;
    }
    // Not found: the slot stays free with its X, XVel and hit counter written.
    if (!found) return true;
    ch.y = static_cast<u16>((bp >> 8) << 4);
    ch.frame = e.sprite;
    ch.owner = ref;
    e.flags = 0x17;
    ch.state = 0;
    ch.vel_y = 0;
    ch.hit_points = e.hp;
    return false;
}

// Entity kind 11 (cs:7D6E): periodic visible spawn, flags 37h, the child raised by
// NextWindRandom & 3Fh.
bool spawn_child_random_y(Sim& g, EntityRef ref) {
    assets::Entity& e = entity_at(g, ref);
    e.timer = sat_inc8(e.timer);
    if (e.period > static_cast<u8>(e.timer >> 2)) return true;
    if (spawn_child_when_visible(g, ref)) return true;
    e.flags = 0x37;
    const u8 r = static_cast<u8>(next_wind_random(g) & 0x3F);
    ChildSlot& ch = child_slot(g, g.st.scratch.last_spawned_child);
    ch.y = static_cast<u16>(ch.y - r);
    return false;
}

// Entity kind 12 (cs:7D1B): with the player below the entity point and 140h..280h away in X
// (or nearer in X and B4h..168h below), the period elapsed: spawn at the point, flags 8Fh,
// timer 0.
bool spawn_child_on_approach(Sim& g, EntityRef ref) {
    assets::Entity& e = entity_at(g, ref);
    const u16 ey = e.y;
    if (s16(g.st.slots.player.y) <= s16(ey)) return true;
    u16 ax = abs16(static_cast<u16>(e.x - g.st.slots.player.x));
    // c/objects.c SpawnChildOnApproach: the near limit is a screen width (the entity point is
    // then off screen wherever the player stands in the follow band); the widescreen simulation
    // measures it in its own width. The far band stays 140h beyond it.
    const int near_px = g.st.view.variant ? g.st.view.geo.width_px : 0x140;
    if (s16(ax) >= near_px + 0x140) return true;
    if (s16(ax) < near_px) {
        ax = static_cast<u16>(g.st.slots.player.y - ey);
        if (s16(ax) >= 0x168) return true;
        if (s16(ax) <= 0xB4) return true;
    }
    e.timer = sat_inc8(e.timer);
    if (e.period > static_cast<u8>(e.timer >> 2)) return true;
    if (spawn_child_at_owner(g, ref)) return true;
    e.flags = 0x8F;
    e.timer = 0;
    return false;
}

}  // namespace

// EntityHandlerTable dispatch (UpdateObjects).
bool run_entity_handler(Sim& g, tables::EntityHandler handler, EntityRef e) {
    using tables::EntityHandler;
    switch (handler) {
    case EntityHandler::SpawnDropOverPlayer: return spawn_drop_over_player(g, e);
    case EntityHandler::SpawnChildWhenVisible: return spawn_child_when_visible(g, e);
    case EntityHandler::SpawnFixedChild: return spawn_fixed_child(g, e);
    case EntityHandler::SpawnChildLatchState37: return spawn_child_latch_state37(g, e);
    case EntityHandler::SpawnChildResetCounters: return spawn_child_reset_counters(g, e);
    case EntityHandler::SpawnChildLatched: return spawn_child_latched(g, e);
    case EntityHandler::SpawnChildWithFlags: return spawn_child_with_flags(g, e);
    case EntityHandler::SpawnChildOnPlayerBox: return spawn_child_on_player_box(g, e);
    case EntityHandler::SpawnChildRandomY: return spawn_child_random_y(g, e);
    case EntityHandler::SpawnChildOnApproach: return spawn_child_on_approach(g, e);
    }
    unreachable_quirk("objects: unknown entity handler");
}

}  // namespace objects_detail
}  // namespace pre2
