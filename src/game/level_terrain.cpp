// Platforms: UpdateTerrainEntities with its falling and moving parts, and TryLandOnTerrainEntity of
// c/level.c. entities.md 11, physics-and-collision.md.
//
// A platform (the reconstruction's terrain entity) is placed by the level: a falling platform
// gives way under the player and comes back up, a moving one travels in one of eight directions,
// speeding up to its cruise speed and reversing after a fixed time. The visible ones are copied
// into render slots 91..97 every frame, and the player can land on them.
#include <array>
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

using namespace level_detail;

namespace {

inline constexpr u16 kRiseStep = 8;            // pixels a falling platform rises per frame back to rest
inline constexpr u8 kMaxFallSpeed = 0xC0;      // 1/16 pixel per frame; the speed stops growing here
inline constexpr u8 kFallAcceleration = 8;
inline constexpr u8 kLandedDelay = 22;         // frames a landed platform waits before it rises
inline constexpr u8 kGroundDeadly = 6;         // GroundTypeTable: deadly ground (a platform falls through it)
inline constexpr u16 kRowsBelowMap = 2;        // a platform falls this far past the map's last row

// TerrainFalling::state.
inline constexpr u8 kFallRest = 0;      // at rest, or rising back to it
inline constexpr u8 kFallFalling = 1;
inline constexpr u8 kFallLanded = 2;

// Falling platform (flags low nibble 8). Its record keeps the rest Y; the displacement below it is
// taken off at entry and added back at the end.
void update_falling_platform(Sim& g, assets::TerrainEntity& e, assets::TerrainFalling& f) {
    GameState& s = g.st;
    s.per_life.platform_delta_x = 0;
    e.y -= f.displacement;
    switch (f.state) {
    case kFallRest: {
        // Back up toward the rest position; ridden, it gives way after its delay (at once when it
        // is still rising with speed left).
        if (static_cast<i16>(f.displacement) < static_cast<i16>(kRiseStep)) {
            f.displacement = 0;
            f.fall_speed = 0;
        } else {
            f.displacement -= kRiseStep;
        }
        if ((e.flags & assets::kTerrainRidden) != 0) {
            bool waits = false;
            if (f.fall_speed == 0) {
                --f.delay;
                waits = f.delay != 0;
            }
            if (!waits) {
                f.state = kFallFalling;
                f.fall_speed = 0;
            }
        }
        break;
    }
    case kFallFalling: {
        const u8 speed = f.fall_speed;
        if (speed < kMaxFallSpeed) f.fall_speed += kFallAcceleration;
        // quirk: the rest and landed states leave PlatformDeltaY stale (entities.md 11).
        const u16 step = speed >> 4;   // whole pixels of this frame's speed
        s.per_life.platform_delta_y = step;
        f.displacement += step;
        // It stops on ground (not on deadly ground), or two rows below the map. The row is
        // compared unsigned: a row above the map counts as below it.
        const i16 col = tile_of(e.x);
        const u16 row = tile_of(e.y + f.displacement);
        const u16 last_row = s.level.map_rows - 1;
        bool stops;
        if (row <= last_row) {
            const u8 tile = s.level.map[static_cast<u16>((row & 0xFF) << 8 | (col & 0xFF))];
            const u8 ground = s.level.tables.ground_type_table[tile];
            stops = ground != 0 && ground != kGroundDeadly;
        } else {
            stops = row - last_row > kRowsBelowMap;
        }
        if (stops) {
            f.state = kFallLanded;
            f.delay = kLandedDelay;
        }
        break;
    }
    case kFallLanded:
        // Once nobody rides it, it waits, then rises and rests with its delay reloaded.
        if ((e.flags & assets::kTerrainRidden) == 0) {
            --f.delay;
            if (f.delay == 0) {
                f.state = kFallRest;
                f.delay = f.reload;
            }
        }
        break;
    default:   // any other state: the platform stays where it is
        break;
    }
    e.y += f.displacement;
}

// The eight directions of a moving platform (flags & 7): up, up-right, right, down-right, down,
// down-left, left, up-left.
struct Direction {
    i8 x;
    i8 y;
};
inline constexpr std::array<Direction, 8> kDirections = {
    {{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}}};

// Moving platform. Its speed (pixels per frame, a signed byte) steps by one toward the target
// speed each frame; at the target it counts frames, and after `period` of them the target
// reverses. A platform at rest that is neither ridden nor always moving stays put.
void update_moving_platform(Sim& g, assets::TerrainEntity& e, assets::TerrainDirectional& d) {
    GameState& s = g.st;
    s.per_life.platform_delta_x = 0;
    s.per_life.platform_delta_y = 0;
    const i8 target = static_cast<i8>(d.target_speed());
    if (d.cur_speed == 0 && target >= 0 && (e.flags & (assets::kTerrainRidden | assets::kTerrainAlways)) == 0) return;
    i8 speed = static_cast<i8>(d.cur_speed);
    if (target != speed) {
        speed += target >= speed ? 1 : -1;
        d.cur_speed = static_cast<u8>(speed);
    }
    // Each component is the speed, its negation or 0, as a signed byte (-(-128) stays -128).
    const Direction dir = kDirections[e.flags & 7];
    const i8 step_x = static_cast<i8>(dir.x * speed);
    const i8 step_y = static_cast<i8>(dir.y * speed);
    s.per_life.platform_delta_x = step_x;
    e.x += step_x;
    s.per_life.platform_delta_y = step_y;
    e.y += step_y;
    if (d.target_speed() == d.cur_speed) {
        u16 cruised = d.counter + 1;
        if (d.period == cruised) {
            d.target = -d.target;   // the whole word (the target speed is its low byte)
            cruised = 0;
        }
        d.counter = cruised;
    }
}

inline constexpr u16 kLandingTestFrame = 7;   // the player frame whose box tests a landing

// TryLandOnTerrainEntity: lands the player on the platform in render slot `slot` when the player
// is above its feet and touches it (tested with player frame 7, at the position the platform will
// carry the player to when it moves down). Returns true when the player landed.
bool try_land_on_platform(Sim& g, unsigned slot) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    const SlotHeader& platform = s.slots.header(slot);
    if (s.per_life.player_on_platform != 0) return false;
    if (static_cast<i16>(platform.y) <= static_cast<i16>(p.y)) return false;
    const u16 saved_y = p.y;
    const i16 carry_y = s.per_life.platform_delta_y;
    if (carry_y >= 0) p.y += carry_y;
    const u16 saved_frame = p.frame;
    p.frame = kLandingTestFrame;
    const bool touches = test_hitbox_overlap(g, kSlotPlayer, slot);
    p.frame = saved_frame;
    p.y = saved_y;
    if (!touches) return false;
    s.per_life.player_on_platform = 1;
    p.motion_shift = 0;
    p.x += s.per_life.platform_delta_x;
    finish_player_landing(g);
    // Stand on the platform's top; above it, ride along with its vertical motion.
    const u16 frame = platform.frame & kFrameNumberMask;
    if (frame >= tables::kFrameMetrics.size()) unreachable_quirk("TryLandOnTerrainEntity: frame past FrameHeights");
    const u16 top = platform.y - tables::kFrameMetrics[frame].height;
    if (static_cast<i16>(p.y) > static_cast<i16>(top)) {
        p.y = top + 1;
        p.vel_y = 1;
    } else {
        p.vel_y = s.per_life.platform_delta_y * 16;
    }
    return true;
}

inline constexpr int kPlatformMarginPx = 32;   // a platform is shown this far beyond the view
inline constexpr i16 kRideMinSpeedY = -16;     // a player rising faster than 1 pixel per frame does not land

}  // namespace

// UpdateTerrainEntities.
void update_terrain_entities(Sim& g) {
    GameState& s = g.st;
    unsigned shown = 0;   // render slots written from 91
    const bool variant = s.view.variant;
    const ViewGeometry& view = s.view.geo;
    s.per_life.player_on_platform = 0;
    for (u16 k = 0; k < assets::kTerrainEntityCount; ++k) {
        assets::TerrainEntity& e = s.live.terrain_entities[k];
        if (e.sprite == assets::kTerrainFree) continue;
        if (e.falling()) {
            auto* f = std::get_if<assets::TerrainFalling>(&e.motion);
            if (f == nullptr) unreachable_quirk("UpdateTerrainEntities: falling record without falling parameters");
            update_falling_platform(g, e, *f);
        } else {
            auto* d = std::get_if<assets::TerrainDirectional>(&e.motion);
            if (d == nullptr) unreachable_quirk("UpdateTerrainEntities: directional record without its parameters");
            update_moving_platform(g, e, *d);
        }
        // The position on screen in pixels (the modern camera's fine X included).
        const i16 screen_x = e.x - camera_px_x(s);
        // c/level.c UpdateTerrainEntities: the window is the view plus 20h on each side
        // (160h x D0h classic); the widescreen simulation also keeps to the region's columns,
        // with the same 20h pixels beyond them (view_terrain_candidate), and writes its own
        // platform pool (16 records: every platform fits).
        if (screen_x >= view.width_px + kPlatformMarginPx || screen_x <= -kPlatformMarginPx) continue;
        if (variant && !view_terrain_candidate(g, e.x)) continue;
        // quirk: more than 7 visible records go on into slots 98.. (STATE_MAP "Terrain overflow").
        const unsigned slot = variant ? terrain_slot_number(shown) : kSlotTerrain0 + shown;
        SlotHeader& h = s.slots.header(slot);
        h.x = e.x;   // X is written before the Y test
        const i16 screen_y = e.y - s.camera.camera_row * 16;
        if (screen_y >= view.height_px + kPlatformMarginPx || screen_y <= -kPlatformMarginPx) continue;
        if (variant) pool_note_use(s, PoolKind::Terrain, shown);
        const bool fresh = h.is_free() && e.sprite != kSlotFree;
        bool new_owner = false;
        if (variant) {
            TerrainSlot& ts = terrain_at(s, shown);
            new_owner = !(ts.link == TerrainRef{k});
            ts.link = TerrainRef{k};
        } else if (shown < kTerrainSlots) {
            TerrainSlot& ts = s.slots.terrain[shown];
            new_owner = shown < kTerrainDrawSlots && !(ts.link == TerrainRef{k});
            ts.link = TerrainRef{k};
        }
        h.y = e.y;
        h.frame = e.sprite;
        if (fresh || new_owner) bump_slot_generation(g, slot);   // identity rules (a), (c)
        if (static_cast<i16>(s.slots.player.vel_y) > kRideMinSpeedY) {
            e.flags |= assets::kTerrainRidden;   // kept only when the player lands on it
            if (try_land_on_platform(g, slot)) {
                ++shown;
                continue;
            }
        }
        e.flags &= ~assets::kTerrainRidden;
        h.y -= 2;   // a platform nobody stands on is shown two pixels higher
        ++shown;
    }
    if (variant) {
        // c/level.c (variant): all sixteen platforms fit; the unused records are freed, no
        // terminator quirk.
        for (; shown < pool_count(s, PoolKind::Terrain); ++shown) {
            SlotHeader& h = s.slots.header(terrain_slot_number(shown));
            if (!h.is_free()) bump_slot_generation(g, terrain_slot_number(shown));
            h.frame = kSlotFree;
        }
        return;
    }
    // The rest of slots 91..97 are freed. quirk: the original counts the free slots down from
    // 7 - shown and tests after the decrement, so with 7 or more visible platforms it wraps and
    // writes FFFFh every 12h bytes across DATA (R2, entities.md 11): not reproducible.
    if (shown >= kTerrainDrawSlots) unreachable_quirk("UpdateTerrainEntities: 7 or more visible terrain entities (R2 terminator wipe)");
    for (unsigned slot = kSlotTerrain0 + shown; slot < kSlotTerrain0 + kTerrainDrawSlots; ++slot) {
        SlotHeader& h = s.slots.header(slot);
        if (!h.is_free()) bump_slot_generation(g, slot);   // identity rule (b)
        h.frame = kSlotFree;
    }
}

}  // namespace pre2
