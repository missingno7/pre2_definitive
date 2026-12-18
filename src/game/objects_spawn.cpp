// Creatures: the spawners of EntityHandlerTable (recon c/objects.c; entities.md 3, enemies.md).
// Each spawner checks its trigger, places one creature and marks itself busy; it answers with the
// creature it placed (its index in the creature pool). Every placed creature starts in state 0 with zero speeds, the spawner's
// sprite as its frame and the spawner's hit points.
#include <optional>
#include <variant>

#include "core/trap.hpp"
#include "game/objects_internal.hpp"
#include "game/present.hpp"
#include "game/tables/entities.hpp"

namespace pre2 {
namespace objects_detail {

namespace {

// Spawner flags at placement (assets::kEnt*). kEntClimbing has a second meaning for a creature
// that cannot climb: when it dies, it keeps its terrain response (entities.md 3, the 0x88 rule).
constexpr u8 kDiesKeepingTerrain = assets::kEntClimbing;
constexpr u8 kFlagsPassive = assets::kEntFall | assets::kEntKeep | assets::kEntBusy | assets::kEntNoHit;   // 0x17
constexpr u8 kFlagsDropper = assets::kEntFall | assets::kEntKeep | assets::kEntBusy;                        // 0x07
constexpr u8 kFlagsOneShot = assets::kEntFall | assets::kEntBusy;                                           // 0x05: retired when killed
constexpr u8 kFlagsHidden = kFlagsPassive | assets::kEntNoBounce;                                           // 0x37
constexpr u8 kFlagsRoller = kDiesKeepingTerrain | assets::kEntTerrain | assets::kEntBusy | assets::kEntKeep |
                            assets::kEntFall;                                                               // 0x8F

// What a spawner answers: the creature it placed, or nothing.
using Placed = std::optional<unsigned>;

// The classic view: 320 x 176 pixels.
constexpr u16 kClassicViewHeight = 176;

// Whether the player's tile lies in the tile box of a kind 0 or 10 spawner: columns box_col to
// box_col + box_cols, rows box_row to box_row + box_rows, compared as unsigned bytes.
bool player_in_tile_box(Sim& g, const assets::Entity& spawner) {
    const int col = tile_of(g.st.slots.player.x) & 0xFF;
    if (col < spawner.box_col() || col - spawner.box_col() > spawner.box_cols()) return false;
    const int row = tile_of(g.st.slots.player.y) & 0xFF;
    if (row < spawner.box_row() || row - spawner.box_row() > spawner.box_rows()) return false;
    return true;
}

// Fills creature c, just allocated for spawner `ref`, at (x, y).
void init_creature(Sim& g, unsigned c, EntityRef ref, i16 x, i16 y) {
    const assets::Entity& spawner = entity_at(g, ref);
    ChildSlot& creature = child_slot(g, c);
    creature.hit_counter = 0;
    g.st.scratch.last_spawned_child = static_cast<u8>(c);   // observed by the trace (LastSpawnedChild)
    creature.x = x;
    creature.y = y;
    creature.frame = spawner.sprite;
    creature.owner = ref;
    creature.vel_x = 0;
    creature.vel_y = 0;
    creature.state = 0;
    creature.hit_points = spawner.hp;
}

// A creature at the spawner point, flags kFlagsPassive. Original: the spawn tail of
// SpawnChildWhenVisible.
Placed spawn_at_spawner(Sim& g, EntityRef ref) {
    const Placed c = alloc_child_record(g);
    if (!c) return std::nullopt;
    assets::Entity& spawner = entity_at(g, ref);
    init_creature(g, *c, ref, spawner.x, spawner.y);
    spawner.flags = kFlagsPassive;
    return c;
}

// Kind 1, and the start of kinds 2..9 and 11: a creature at the spawner point when the point is
// in the camera window. Original: SpawnChildWhenVisible.
Placed spawn_when_visible(Sim& g, EntityRef ref) {
    const assets::Entity& spawner = entity_at(g, ref);
    if (!is_in_camera_window(g, spawner.x, spawner.y)) return std::nullopt;
    return spawn_at_spawner(g, ref);
}

// spawn_when_visible with the spawner's flags then set to `flags`.
Placed spawn_when_visible_with_flags(Sim& g, EntityRef ref, u8 flags) {
    const Placed c = spawn_when_visible(g, ref);
    if (c) entity_at(g, ref).flags = flags;
    return c;
}

// Kind 0, the dropper: with the player in the tile box, a creature a view height above the
// player and half a view width + 32 px to its side, the sides alternating (left first).
// Original: SpawnDropOverPlayer.
Placed spawn_dropper(Sim& g, EntityRef ref) {
    assets::Entity& spawner = entity_at(g, ref);
    if (!player_in_tile_box(g, spawner)) return std::nullopt;
    const Placed c = alloc_child_record(g);
    if (!c) return std::nullopt;
    // c/objects.c SpawnDropOverPlayer: the widescreen simulation measures in its own view.
    const ViewState& v = g.st.view;
    const i16 side = static_cast<i16>((v.variant ? v.geo.width_px : kClassicViewWidth) / 2 + 32);
    const u16 above = v.variant ? v.geo.height_px : kClassicViewHeight;
    g.st.per_life.spawn_side_toggle ^= 1;
    const bool left = g.st.per_life.spawn_side_toggle != 0;
    init_creature(g, *c, ref, wrap16(g.st.slots.player.x + directed(side, left)), wrap16(g.st.slots.player.y - above));
    spawner.flags = kFlagsDropper;
    return c;
}

// Kind 4, the pendulum: a visible spawn that starts the swing at angle 0 with no speed.
// Original: SpawnChildResetCounters.
Placed spawn_pendulum(Sim& g, EntityRef ref) {
    const Placed c = spawn_when_visible_with_flags(g, ref, kFlagsOneShot);
    if (!c) return std::nullopt;
    auto& p = std::get<assets::KindOrbit>(entity_at(g, ref).params);
    p.angle = 0;
    p.rate = 0;
    return c;
}

// Kind 9, the patroller: its speed restarts at 0 on every call, placed or not. A visible spawn
// that keeps the spawner's own flags (only kind 9 does), | kFlagsOneShot, and on level 6 dies
// keeping its terrain. Original: SpawnChildWithFlags.
Placed spawn_patroller(Sim& g, EntityRef ref) {
    assets::Entity& spawner = entity_at(g, ref);
    std::get<assets::KindPatrol>(spawner.params).speed = 0;
    const u8 template_flags = spawner.flags;
    const Placed c = spawn_when_visible(g, ref);
    if (!c) return std::nullopt;
    u8 flags = static_cast<u8>(template_flags | kFlagsOneShot);
    if (g.st.game.current_level == 6) flags = static_cast<u8>(flags | kDiesKeepingTerrain);
    spawner.flags = flags;
    return c;
}

// The charger's landing row: the first ground cell with two free cells above it, searched
// upward from 4 rows below the player for at most 10 rows, skipping rows past the map's bottom and
// stopping above row 3. Original: the search of SpawnChildOnPlayerBox.
std::optional<u16> charger_landing_cell(Sim& g, i16 x) {
    constexpr int kRowsBelowPlayer = 4;
    constexpr int kTries = 10;
    constexpr int kTopRow = 3;
    const auto is_ground = [&g](u16 cell) { return g.st.level.tables.ground_type_table[g.st.level.map[cell]] != 0; };
    // Row and column are bytes; the row below the player wraps to the top past row 255.
    u16 cell = static_cast<u16>((((tile_of(g.st.slots.player.y) & 0xFF) + kRowsBelowPlayer) << 8) | (tile_of(x) & 0xFF));
    const u16 map_end = static_cast<u16>(g.st.level.map_rows << 8);
    for (int tries = 0; tries < kTries; ++tries) {
        if (cell < map_end && is_ground(cell) && !is_ground(cell_above(cell)) && !is_ground(cell_above(cell_above(cell))))
            return cell;
        cell = cell_above(cell);
        if (static_cast<i16>(cell) < kTopRow * kMapRow) break;
    }
    return std::nullopt;
}

// Kind 10, the charger: with the player in the tile box and the period elapsed, a creature at the
// player's X plus the next of the 8 spawn offsets, on the ground (charger_landing_cell). On level
// 5 none appears while the screen shakes or after the tree is beaten. Original:
// SpawnChildOnPlayerBox.
Placed spawn_charger(Sim& g, EntityRef ref) {
    if (g.st.game.current_level == 5 && (g.st.per_life.shake_magnitude != 0 || g.st.level5.level5_phase == 3))
        return std::nullopt;
    assets::Entity& spawner = entity_at(g, ref);
    if (!tick_entity_period(spawner)) return std::nullopt;
    if (!player_in_tile_box(g, spawner)) return std::nullopt;
    const Placed c = alloc_child_record(g);
    if (!c) return std::nullopt;
    // These fields are written before the ground search; when it fails the record stays free
    // with them, the offset has advanced and the timer keeps running, so it retries every frame.
    ChildSlot& creature = child_slot(g, *c);
    creature.hit_counter = 0;
    g.st.scratch.last_spawned_child = static_cast<u8>(*c);   // observed by the trace, also when the search fails
    u8& next_offset = g.st.level.player_box_spawn_index;
    const i16 player = player_x(g);
    const i16 x = wrap16(player + tables::kPlayerBoxSpawnOffsets[next_offset & 7]);
    next_offset = static_cast<u8>((next_offset + 1) & 7);
    creature.x = x;
    creature.vel_x = x > player ? kFaceLeft : i16{0};
    const std::optional<u16> ground = charger_landing_cell(g, x);
    if (!ground) return std::nullopt;
    creature.y = wrap16((*ground >> 8) * kTilePx);
    creature.frame = spawner.sprite;
    creature.owner = ref;
    spawner.flags = kFlagsPassive;
    creature.state = 0;
    creature.vel_y = 0;
    creature.hit_points = spawner.hp;
    return c;
}

// Kind 11, the ambusher: after the period, a visible spawn, hidden, raised by a random 0..63 px.
// Original: SpawnChildRandomY.
Placed spawn_ambusher(Sim& g, EntityRef ref) {
    assets::Entity& spawner = entity_at(g, ref);
    if (!tick_entity_period(spawner)) return std::nullopt;
    const Placed c = spawn_when_visible(g, ref);
    if (!c) return std::nullopt;
    spawner.flags = kFlagsHidden;
    const u8 rise = static_cast<u8>(next_wind_random(g) & 0x3F);
    child_slot(g, *c).y -= rise;
    return c;
}

// Kind 12, the roller: launched from the spawner point at a player below it, from one view width
// to 320 px more away in X, or nearer in X and 181..359 px below. The timer advances only on frames
// that pass this test. Original: SpawnChildOnApproach.
Placed spawn_roller(Sim& g, EntityRef ref) {
    constexpr int kMinDrop = 0xB4;
    constexpr int kMaxDrop = 0x168;
    assets::Entity& spawner = entity_at(g, ref);
    if (player_y(g) <= spawner.y) return std::nullopt;
    // c/objects.c SpawnChildOnApproach: the near limit is a view width (the spawner point is then
    // off screen wherever the player stands in the follow band); the widescreen simulation
    // measures it in its own width. The far limit stays 320 px beyond it.
    const int near_x = g.st.view.variant ? g.st.view.geo.width_px : kClassicViewWidth;
    const int distance_x = static_cast<i16>(pixel_distance(spawner.x, g.st.slots.player.x));   // compared signed
    if (distance_x >= near_x + kClassicViewWidth) return std::nullopt;
    if (distance_x < near_x) {
        const int drop = signed_delta(g.st.slots.player.y, spawner.y);
        if (drop >= kMaxDrop || drop <= kMinDrop) return std::nullopt;
    }
    if (!tick_entity_period(spawner)) return std::nullopt;
    const Placed c = spawn_at_spawner(g, ref);
    if (!c) return std::nullopt;
    spawner.flags = kFlagsRoller;
    spawner.timer = 0;
    return c;
}

}  // namespace

// The spawner of a kind (EntityHandlerTable): the creature it placed, if any.
std::optional<unsigned> run_entity_handler(Sim& g, tables::EntityHandler handler, EntityRef e) {
    using tables::EntityHandler;
    switch (handler) {
    case EntityHandler::SpawnDropOverPlayer: return spawn_dropper(g, e);
    case EntityHandler::SpawnChildWhenVisible: return spawn_when_visible(g, e);
    case EntityHandler::SpawnFixedChild: return spawn_when_visible_with_flags(g, e, kFlagsOneShot);
    case EntityHandler::SpawnChildLatchState37: return spawn_when_visible_with_flags(g, e, kFlagsHidden);
    case EntityHandler::SpawnChildResetCounters: return spawn_pendulum(g, e);
    case EntityHandler::SpawnChildLatched: return spawn_when_visible_with_flags(g, e, kFlagsOneShot);
    case EntityHandler::SpawnChildWithFlags: return spawn_patroller(g, e);
    case EntityHandler::SpawnChildOnPlayerBox: return spawn_charger(g, e);
    case EntityHandler::SpawnChildRandomY: return spawn_ambusher(g, e);
    case EntityHandler::SpawnChildOnApproach: return spawn_roller(g, e);
    }
    unreachable_quirk("objects: unknown entity handler");
}

}  // namespace objects_detail
}  // namespace pre2
