// Player tile collision: the collision pass, the ground and head contact, the bridge dip, the
// side, ground and ceiling tile handlers, landing and slopes (recon c/player.c
// UpdatePlayerCollision, UpdatePlayerTileContact and the tile handlers;
// physics-and-collision.md 5-9).
//
// Map cells are u16: cell = row * 256 + column. Cell arithmetic wraps at 16 bits, as in the
// original, and the map holds all 65536 cells, so a wrapped cell is still a map read.
#include <cstdlib>

#include "core/trap.hpp"
#include "game/player.hpp"
#include "game/original_layout.hpp"
#include "game/player_internal.hpp"
#include "game/present.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

namespace {

using tables::TileHandler;


// Side tile classes (SideTileClassTable): 0 open, 1 a wall, 2 deadly. Bit 0 marks the solid wall
// (the head push and the corner push read only this bit). Above the foot row only classes 2 and 4
// act; quirk: class 4 runs the ground handler through the side table's overlap with the ground
// handlers (physics-and-collision.md 8), and no shipped tile has it.
constexpr u8 kSideClassSolidBit = 0x01;
constexpr u8 kSideClassDeadly = 2;
constexpr u8 kSideClassGroundAlias = 4;

// The side scan looks this many pixels ahead of the hero's X in the direction he moves (at rest,
// at his X): the hero's leading edge, not a view size.
constexpr i16 kSideScanReach = 9;

constexpr i16 kHardLandingDrop = 32;    // px below the last landing
constexpr i16 kHardLandingSpeed = 80;
constexpr u8 kHardLandingFall = 10;     // frames of falling: more bounces
constexpr u8 kQuakeLandingFall = 20;    // frames of falling with kQuakeLandingSpeed: a quake
constexpr i16 kQuakeLandingSpeed = 160;
constexpr u8 kQuakeShake = 8;           // ShakeMagnitude of a quake landing
constexpr i16 kLandingBounceSpeed = -32;
constexpr u16 kFrameHardLanding = kFrameFalling;   // a hard landing keeps the falling body
constexpr u8 kLandingDustFall = 4;      // longer falls raise dust on landing

u8 side_class_of(const Sim& g, u8 tile) { return g.st.level.tables.side_tile_class_table[tile]; }
bool is_solid_side(const Sim& g, u16 cell) { return (side_class_of(g, g.st.level.tile_at(cell)) & kSideClassSolidBit) != 0; }

// Neighbouring cells; wrapping at 16 bits.
u16 cell_beside(u16 cell, int columns) { return static_cast<u16>(cell + columns); }

void run_tile_handler(Sim& g, TileHandler h, u16 cell, u8& scan_height);

// Original: RefreshChangedTile. A tile of class 1 or more redraws the whole view; class 0 only
// the cell.
void refresh_changed_tile(Sim& g, u16 cell, u16 tile) {
    // a tile id past FFh would read TileClassTable out of range (a dip on tile FFh or a walk-back
    // below tile 0 through flags of the preceding table): no shipped tile set does this
    if (tile >= 0x100) unreachable_quirk("RefreshChangedTile: tile id outside 00h..FFh");
    if (g.st.level.tile_class_table[tile] >= 1) {
        g.st.tile_view.overlay_tiles_in_view = 1;
        g.st.tile_view.request_full_redraw();
        return;
    }
    redraw_tile_if_visible(g, static_cast<u8>(tile), cell);
}

// A bridge sags under the player (Original: the bridge dip of UpdatePlayerTileContact;
// physics-and-collision.md 6). A bridge tile is drawn by a run of consecutive tile ids that carry
// the dip flag. The previously dipped cell steps back to the first id of its run; then a ground
// cell with the dip flag becomes the dipped cell and shows the next id.
void update_bridge_dip(Sim& g, u16 ground_cell) {
    u16& dipped_cell = g.st.session.bridge_dip_cell;
    // quirk: the dipped cell is never reset (SessionState::bridge_dip_cell); after a level change
    // it is a cell of the previous level's map, stepped back here in the new one.
    if (dipped_cell != kNoBridgeDip) {
        const u16 cell = dipped_cell;
        u16 tile = g.st.level.tile_at(cell);
        for (;;) {
            --tile;
            if ((tile_flags_wide(g, tile) & assets::kTileFlagDip) == 0) {
                dipped_cell = kNoBridgeDip;
                break;
            }
            g.st.level.map[cell] = static_cast<u8>(tile);
            refresh_changed_tile(g, cell, tile);
        }
    }
    const u16 tile = g.st.level.tile_at(ground_cell);
    if ((g.st.level.tables.tile_flags_table[tile] & assets::kTileFlagDip) != 0) {
        dipped_cell = ground_cell;
        const u16 dipped_tile = tile + 1;
        g.st.level.map[ground_cell] = static_cast<u8>(dipped_tile);
        refresh_changed_tile(g, ground_cell, dipped_tile);
    }
}

// Original: SpawnFireflyAtPlayer. The first free fly starts at the player (flies use 1/8
// pixels), at rest; its timer is kept. None free: nothing.
void spawn_fly_at_player(Sim& g) {
    const PlayerSlot& p = g.st.slots.player;
    for (Fly& f : g.st.life.flies) {
        if (!f.is_free()) continue;
        f.x = wrap16(p.x << 3);   // 16-bit: the high bits are lost
        f.y = wrap16(p.y << 3);
        f.vel_x = 0;
        f.vel_y = 0;
        f.flee = 0;
        return;
    }
}

// Original: SideTileWallImpactHandler. Side class 0 (open): a tile with the wall-impact flag
// releases a fly.
void side_tile_wall_impact_handler(Sim& g, u16 cell) {
    if ((g.st.level.tables.tile_flags_table[g.st.level.tile_at(cell)] & assets::kTileFlagWallImpact) != 0) {
        spawn_fly_at_player(g);
    }
}

// The surface of a tile under the player, in pixels below the top of its cell (Original:
// SlopeHeightOffset; state.hpp surface_depth).
i16 surface_offset(const Sim& g, i16 property) { return surface_depth(property, g.st.slots.player.x); }

// The surface property of the tile in `cell`, as a signed byte.
i16 signed_surface_property(const Sim& g, u16 cell) {
    return static_cast<i8>(g.st.live.tile_solid_props[g.st.level.tile_at(cell)]);
}
// The same, as an unsigned byte: some readers zero-extend it.
i16 unsigned_surface_property(const Sim& g, u16 cell) { return g.st.live.tile_solid_props[g.st.level.tile_at(cell)]; }

// Original: LandPlayerOnGround. Lands on the ground cell (unless rising through it): the feet go
// to the tile's surface, sinking at most one fall step into it. A long fall raises dust; a long,
// fast fall onto ground well below the last landing bounces instead of landing, and may shake
// the screen. There is no fall damage.
void land_player_on_ground(Sim& g, u16 cell) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    PerLifeBlock& pl = s.per_life;
    p.motion_shift = 0;
    if (p.vel_y < 0) {
        set_player_airborne(g);
        return;
    }
    pl.player.flight = 0;
    p.y &= ~0x0F;   // the top of the cell row the feet are in
    const i16 property = signed_surface_property(g, cell);
    if (property != 0) {
        i16 offset = surface_offset(g, property);
        const i16 fall_step = pixel_step(p.vel_y);
        if (fall_step > 0 && offset >= fall_step) offset = fall_step;
        p.y += offset;
    } else {
        // no surface in this cell: a surface in the cell above (the foot row) lifts the feet
        const i16 above = unsigned_surface_property(g, cell_above(cell));
        if (above != 0) {
            const i16 offset = surface_offset(g, above);
            if (offset < 16) p.y += offset - 16;
        }
    }
    if (pl.player.fall_counter > kLandingDustFall) {
        emit_dust(g);
        const i16 drop = p.y - pl.player.last_land_y;
        if (drop >= kHardLandingDrop && p.vel_y >= kHardLandingSpeed) {
            pl.player.last_land_y = p.y;
            if (pl.player.fall_counter >= kQuakeLandingFall && p.vel_y > kQuakeLandingSpeed) pl.shake.magnitude = kQuakeShake;
            if (pl.player.fall_counter > kHardLandingFall) {
                // a bounce: no landing this frame (the speed only where the level lets hard
                // landings bounce)
                if (s.live.header.level_flags.hard_landings_bounce()) p.vel_y = kLandingBounceSpeed;
                p.frame = with_frame_number(p.frame, kFrameHardLanding);
                pl.player.fall_counter = 0;
                return;
            }
        }
    }
    p.vel_y = 0;
    finish_player_landing(g);
}

// Original: GroundTileSnapOrFall. Ground type 0 (no ground): standing still over a surface in the
// next row down (a step or a slope going down), the player moves down a row onto it; otherwise
// the player is in the air. The tile's property byte is read unsigned.
void ground_tile_snap_or_fall(Sim& g, u16 cell) {
    PlayerSlot& p = g.st.slots.player;
    if (p.vel_y == 0) {
        const u16 lower_cell = cell_below(cell);
        const i16 property = unsigned_surface_property(g, lower_cell);
        if (property != 0 && surface_offset(g, property) < 16) {
            p.y += 16;
            land_player_on_ground(g, lower_cell);
            return;
        }
    }
    set_player_airborne(g);
}

// Original: GroundTileReleaseLand. Ground type 5: a floor the player drops through while Down was
// held in the last four frames.
void ground_tile_release_land(Sim& g, u16 cell) {
    g.st.slots.player.motion_shift = 0;
    if (g.st.per_life.player.landing_block_timer != 0) set_player_airborne(g);
    else land_player_on_ground(g, cell);
}

// Original: GroundTileLandTraction1/2/3. Ground types 2..4: slippery ground.
void ground_tile_land_traction(Sim& g, u16 cell, u8 motion_shift) {
    land_player_on_ground(g, cell);
    g.st.slots.player.motion_shift = motion_shift;
}

// Original: CeilingTileHeadBump. Head class 1 (a low ceiling): a moving player stops and is put
// back below the ceiling cell.
void ceiling_tile_head_bump(Sim& g, u8& scan_height) {
    PlayerSlot& p = g.st.slots.player;
    if (p.vel_y != 0) {
        p.vel_y = 0;
        p.y = wrap16((p.y & ~0x0F) + 16);
        return;
    }
    // The original compares the frame word's low byte. Its flags are in the high byte and the
    // hero's body frames are below 100h (the null animation walk's 1651h reads as 51h, neither of
    // the two), so this is the body frame.
    const u8 body = lo8(p.frame);
    if (body == kFrameIdleFist || body == kFrameCrouchWalk) return;
    // quirk: a standing player would be pushed along by a record the original never set up: its
    // pointer is 0, so the record is the first two words of its data (X 0x5651, Y 0x5756), cell
    // 0x7565 in the shipped image (physics-and-collision.md 9, STATE_MAP.md CeilingPushPtr; the
    // spec's 'KEYB.SQZ' reading of those words is superseded by open question 1). If that cell is
    // solid, the record's X moves 16 px away from a solid cell on its left (else toward it), and
    // the scan height becomes the push's high byte (00h / FFh).
    const u16 cell = cell_at(static_cast<i16>(null_record_x(g)), static_cast<i16>(kNullRecordY));
    if (!is_solid_side(g, cell)) return;
    const i16 push = is_solid_side(g, cell_beside(cell, -1)) ? 16 : -16;
    null_record_x(g) = static_cast<u16>(null_record_x(g) + push);
    scan_height = push < 0 ? 0xFF : 0x00;
}

// Runs a SideTileHandlers / GroundTileHandlers / CeilingTileHandlers entry for `cell`.
// `scan_height` is the side scan's height, which only the head bump overwrites.
void run_tile_handler(Sim& g, TileHandler h, u16 cell, u8& scan_height) {
    switch (h) {
    case TileHandler::OpenSide: side_tile_wall_impact_handler(g, cell); return;
    case TileHandler::Wall: block_player_horizontal(g); return;
    case TileHandler::Deadly: kill_player(g); return;
    case TileHandler::NoGround: ground_tile_snap_or_fall(g, cell); return;
    case TileHandler::Ground: land_player_on_ground(g, cell); return;
    case TileHandler::Slippery1: ground_tile_land_traction(g, cell, 1); return;
    case TileHandler::Slippery2: ground_tile_land_traction(g, cell, 2); return;
    case TileHandler::Slippery3: ground_tile_land_traction(g, cell, 3); return;
    case TileHandler::DropThroughFloor: ground_tile_release_land(g, cell); return;
    case TileHandler::NoCeiling: return;
    case TileHandler::LowCeiling: ceiling_tile_head_bump(g, scan_height); return;
    }
}

// Original: DispatchSideTileHandler. The side handler of the tile in `cell`: open (flies),
// wall, or deadly. The caller's scan height is kept. quirk: classes 3..12 would alias the ground
// and ceiling tables (physics-and-collision.md 8); shipped maps use 0..2.
void dispatch_side_tile_handler(Sim& g, u16 cell) {
    const u8 side_class = side_class_of(g, g.st.level.tile_at(cell));
    if (side_class >= tables::kSideTileHandlers.size()) unreachable_quirk("side tile class past the aliased handler tables");
    u8 discarded_scan_height = 0;
    run_tile_handler(g, tables::kSideTileHandlers[side_class], cell, discarded_scan_height);
}

// A side cell above the foot row (the body's cells): only the deadly class and the ground alias
// act there. Original: DispatchSideTileClass24.
void dispatch_upper_body_side_tile(Sim& g, u16 cell) {
    const u8 side_class = side_class_of(g, g.st.level.tile_at(cell));
    if (side_class != kSideClassGroundAlias && side_class != kSideClassDeadly) return;
    u8 discarded_scan_height = 0;
    run_tile_handler(g, tables::kSideTileHandlers[side_class], cell, discarded_scan_height);
}

// Original: UpdatePlayerTileContact. The ground under the foot cell (with the bridge dip), then,
// moving up or standing, the ceiling above it and the corner push out of a wall. May overwrite
// the side scan's height.
void update_player_tile_contact(Sim& g, u16 foot_cell, u8& scan_height) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    if (p.y <= -1) {
        // above the map: nothing to touch
        apply_air_motion_anim(g);
        s.per_life.player.ground_contact = GroundContact::AboveMap;
        return;
    }
    const u16 ground_cell = cell_below(foot_cell);
    // rows below the map read as tile 0 (the row is the cell's high byte, compared unsigned)
    const u8 ground_tile = s.level.map_rows > (ground_cell >> 8) ? g.st.level.tile_at(ground_cell) : 0;
    const u8 ground_type = s.level.tables.ground_type_table[ground_tile];
    if (s.session.bridge_dip_cell != ground_cell) update_bridge_dip(g, ground_cell);
    // quirk: types 7..9 alias CeilingTileHandlers; types >= 10 would read the tree leaves' records (L5Projectile)
    // (physics-and-collision.md 7; not in shipped data)
    if (ground_type >= tables::kGroundTileHandlers.size()) unreachable_quirk("ground type past the aliased handler tables");
    run_tile_handler(g, tables::kGroundTileHandlers[ground_type], ground_cell, scan_height);

    if (foot_cell < kMapRow) return;   // no row above
    const u16 head_cell = cell_above(foot_cell);
    if (p.vel_y > 0) return;
    const u8 head_tile = g.st.level.tile_at(head_cell);
    const bool foot_in_wall = is_solid_side(g, foot_cell);
    const u8 ceiling = s.level.tables.tile_flags_table[head_tile] & assets::kTileFlagCeilingMask;
    // quirk: indices >= 3 would read the tree leaves' records (L5Projectile) (physics-and-collision.md 9; not in data)
    if (ceiling >= tables::kCeilingTileHandlers.size()) unreachable_quirk("ceiling index past CeilingTileHandlers");
    run_tile_handler(g, tables::kCeilingTileHandlers[ceiling], head_cell, scan_height);
    if (!foot_in_wall || p.y <= 0) return;
    // Feet inside a wall: pushed 2 px toward an open neighbour in the foot row, against the motion
    // first. quirk: the scan height becomes the high byte of the push (or of the direction tried
    // last, when both sides are walls): 00h to the right, FFh to the left (physics-and-collision.md
    // 6, 8).
    const i16 against_motion = p.vel_x > 0 ? -1 : 1;
    const i16 with_motion = -against_motion;
    if (side_class_of(g, g.st.level.tile_at(cell_beside(foot_cell, against_motion))) == 0) {
        p.x += 2 * against_motion;
        scan_height = against_motion < 0 ? 0xFF : 0x00;
    } else if (side_class_of(g, g.st.level.tile_at(cell_beside(foot_cell, with_motion))) == 0) {
        p.x += 2 * with_motion;
        scan_height = with_motion < 0 ? 0xFF : 0x00;
    } else {
        scan_height = with_motion < 0 ? 0xFF : 0x00;
    }
}

}  // namespace

// Original: UpdatePlayerCollision. The out-of-view death, the ground and head contact, the
// airborne tail and the side scan (walls at the foot row, deadly tiles above it up to the body's
// height).
void update_player_collision(Sim& g) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    PerLifeBlock& pl = s.per_life;
    // The foot row (the cell row above the one the Y is in) as a cell offset. The original moves
    // the row to the high byte by swapping the bytes of the 16-bit row. quirk: on the top row of
    // the map (Y 0..15) the row is -1 (0xFFFF), which the swap keeps: the foot cell is then one
    // cell to the left in row 0, not in the row above the map.
    const u16 foot_row = static_cast<u16>(tile_of(p.y) - 1);
    const u16 foot_row_cells = static_cast<u16>(foot_row << 8 | foot_row >> 8);
    u8 scan_height = frame_height_as_read(g, p.frame);
    const i16 leading_edge = p.vel_x > 0 ? kSideScanReach : p.vel_x < 0 ? -kSideScanReach : 0;

    // Out of view: more than the view's rows / columns from the camera (absolute values compared
    // unsigned), above the camera in a level whose view sinks (LevelFlags bit 2), or below
    // the map. c/player.c UpdatePlayerCollision: the view's rows (11) and columns (20).
    const i16 rows_off = static_cast<i16>(tile_of(p.y) - s.camera.camera_row);
    const i16 cols_off = static_cast<i16>(tile_of(p.x) - s.camera.camera_col);
    bool out = std::abs(rows_off) > s.view.geo.rows || std::abs(cols_off) > s.view.geo.cols;
    if (!out && s.live.header.level_flags.view_sinks()) out = p.y < static_cast<i16>(s.camera.row_px());
    if (!out && p.y >= 0) out = p.y > (s.level.map_rows + 1) * 16;
    if (out) {
        if (s.game.current_level == kLevelFinalRun) pl.outcome.game_end = GameEnd::Ending;
        else kill_player(g);
    }

    pl.player.ground_contact = GroundContact::None;
    update_player_tile_contact(g, cell_beside(foot_row_cells, tile_of(p.x)), scan_height);

    if (pl.player.ground_contact == GroundContact::InAir) {
        if (!pl.player.on_platform) {
            apply_air_motion_anim(g);
            if (p.vel_y > 0) ++pl.player.fall_counter;
        } else {
            finish_player_landing(g);
            pl.player.fall_counter = 0;
        }
    } else {
        pl.player.fall_counter = 0;
    }

    if (p.y <= 0) return;
    const i16 leading_x = p.x + leading_edge;
    const u16 side_cell = cell_beside(foot_row_cells, tile_of(leading_x));
    dispatch_side_tile_handler(g, side_cell);
    // The cells above, one per further 16 px of the scan height (physics-and-collision.md 8).
    for (u16 cell = side_cell; cell >= kMapRow && scan_height > 16;) {
        cell = cell_above(cell);
        scan_height -= 16;
        dispatch_upper_body_side_tile(g, cell);
    }
}

}  // namespace pre2
