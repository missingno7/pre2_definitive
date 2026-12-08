// Player tile collision: UpdatePlayerCollision, UpdatePlayerTileContact, the bridge dip, the
// side / ground / ceiling tile handlers (TileHandler dispatch), landing and slopes
// (recon c/player.c; MODULE3 cs:5A96..5CCA, 63xx..66D2; physics-and-collision.md 5-9).
#include "core/trap.hpp"
#include "game/player.hpp"
#include "game/player_internal.hpp"
#include "game/present.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

namespace {

using tables::TileHandler;

u8 map_at(const Sim& g, u16 cell) { return g.st.level.map[cell]; }
u8 side_class_of(const Sim& g, u8 tile) { return g.st.level.tables.side_tile_class_table[tile]; }

// TileFlagsTable[index] for the 16-bit index of the bridge walk-back: quirk: below tile 0 the
// index wraps to FFFFh.. and reads the end of GroundTypeTable, the bytes before the table.
u8 tile_flags_wide(const Sim& g, u16 index) {
    if (index < 0x100) return g.st.level.tables.tile_flags_table[index];
    if (index >= 0xFF00) return g.st.level.tables.ground_type_table[index & 0xFF];
    unreachable_quirk("TileFlagsTable read far outside the table");
}

void run_tile_handler(Sim& g, TileHandler h, u16 di, u8& dh);

// RefreshChangedTile (MODULE3): class >= 1 marks the grid dirty and requests a full redraw;
// class 0 redraws the tile.
void refresh_changed_tile(Sim& g, u16 di, u16 tile) {
    // a tile id past FFh would read TileClassTable out of range (a dip on tile FFh or a walk-back
    // below tile 0 through flags of the preceding table): no shipped tile set does this
    if (tile >= 0x100) unreachable_quirk("RefreshChangedTile: tile id outside 00h..FFh");
    if (g.st.level.tile_class_table[tile] >= 1) {
        g.st.camera.grid_dirty_flag = 1;
        request_full_redraw(g);
        return;
    }
    redraw_tile_if_visible(g, lo8(tile), di);
}

// Bridge dip (UpdatePlayerTileContact loc_5BBA..5C01): the dipped cell walks back while the next
// lower id has TileFlagsTable 20h; a new ground tile with 20h steps up one id and dips.
void bridge_dip_update(Sim& g, u16 di) {
    u16& dip = g.st.session.bridge_dip_tile;
    if (dip != 0x55AA) {
        const u16 old = dip;
        u16 bx = map_at(g, old);
        for (;;) {
            bx = w16(bx - 1);
            if ((tile_flags_wide(g, bx) & 0x20) == 0) {
                dip = 0x55AA;
                break;
            }
            g.st.level.map[old] = lo8(bx);
            refresh_changed_tile(g, old, bx);
        }
    }
    // loc_5BE8: the new ground tile
    u16 bx = map_at(g, di);
    if ((g.st.level.tables.tile_flags_table[bx] & 0x20) != 0) {
        dip = di;
        bx = w16(bx + 1);
        g.st.level.map[di] = lo8(bx);
        refresh_changed_tile(g, di, bx);
    }
}

// SpawnFireflyAtPlayer (MODULE3): the first free firefly (X 55AAh) at the player (1/8 px);
// +4, +5, +7 cleared, the timer +6 kept. None free: nothing.
void spawn_firefly_at_player(Sim& g) {
    const PlayerSlot& p = g.st.slots.player;
    for (Firefly& f : g.st.life.fireflies) {
        if (f.x != kFireflyFree) continue;
        f.x = w16(p.x << 3);
        f.y = w16(p.y << 3);
        f.vel_x = 0;
        f.vel_y = 0;
        f.flee = 0;
        return;
    }
}

// SideTileWallImpactHandler (MODULE3): side class 0: a firefly when the tile has flag 10h.
void side_tile_wall_impact_handler(Sim& g, u16 di) {
    if ((g.st.level.tables.tile_flags_table[map_at(g, di)] & assets::kTileFlagWallImpact) != 0) {
        spawn_firefly_at_player(g);
    }
}

// SlopeHeightOffset (MODULE3 cs:6623): AX = property byte (as the caller loaded AX). Bits 4/5:
// (low nibble +- (PlayerX & 0Fh) / 3), sign-extended; neither bit: AX unchanged.
u16 slope_height_offset(const Sim& g, u16 ax) {
    const u8 prop = lo8(ax);
    if ((prop & 0x30) == 0) return ax;
    const u8 q = static_cast<u8>((g.st.slots.player.x & 0x0F) / 3);
    const u8 h = prop & 0x0F;
    const u8 al = (prop & 0x10) != 0 ? static_cast<u8>(q + h) : static_cast<u8>(h - q);
    return sx8(al);
}

// LandPlayerOnGround (MODULE3 cs:6420): lands on the ground cell DI.
void land_player_on_ground(Sim& g, u16 di) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    p.motion_shift = 0;
    if (s16(p.vel_y) < 0) {
        set_player_airborne(g);
        return;
    }
    s.per_life.player_air_flags = 0;
    p.y = with_lo8(p.y, static_cast<u8>(lo8(p.y) & 0xF0));
    u16 ax = sx8(s.live.tile_solid_props[map_at(g, di)]);
    if (ax != 0) {
        ax = slope_height_offset(g, ax);
        const i16 bx = s16(sar16(p.vel_y, 4));
        if (bx > 0 && s16(ax) >= bx) ax = w16(bx);
        p.y = w16(p.y + ax);
    } else {
        // AH is 0 here (the cbw of the zero byte): the property is zero-extended
        const u8 p2 = s.live.tile_solid_props[map_at(g, w16(di - 0x100))];
        if (p2 != 0) {
            ax = slope_height_offset(g, p2);
            if (s16(ax) < 0x10) p.y = w16(p.y + w16(ax - 0x10));
        }
    }
    // loc_647C: landing impact
    if (s.per_life.fall_counter > 4) {
        emit_player_trail(g);
        const i16 d = s16(w16(p.y - s.per_life.last_land_y));
        if (d >= 0x20 && s16(p.vel_y) >= 0x50) {
            s.per_life.last_land_y = p.y;
            if (s.per_life.fall_counter >= 0x14 && s16(p.vel_y) > 0xA0) s.per_life.shake_magnitude = 8;
            if (s.per_life.fall_counter > 0x0A) {   // loc_64B3: bounce, no FinishPlayerLanding
                if ((s.live.header.level_flags & 1) == 0) p.vel_y = 0xFFE0;
                p.frame = static_cast<u16>((p.frame & 0xE000) | 0x0C);
                s.per_life.fall_counter = 0;
                return;
            }
        }
    }
    p.vel_y = 0;   // loc_64D9: soft landing
    finish_player_landing(g);
}

// GroundTileSnapOrFall (MODULE3 cs:6601): ground type 0: at rest over a solid tile one row below
// (offset < 10h): PlayerY += 10h and land there; else airborne. AH is 0 at every entry (the
// dispatchers leave AX = the type or class), so the property is zero-extended.
void ground_tile_snap_or_fall(Sim& g, u16 di) {
    if (g.st.slots.player.vel_y == 0) {
        const u8 prop = g.st.live.tile_solid_props[map_at(g, w16(di + 0x100))];
        if (prop != 0) {
            const u16 off = slope_height_offset(g, prop);
            if (s16(off) < 0x10) {
                di = w16(di + 0x100);
                g.st.slots.player.y = w16(g.st.slots.player.y + 0x10);
                land_player_on_ground(g, di);   // jmp GroundTileLand
                return;
            }
        }
    }
    set_player_airborne(g);
}

// GroundTileReleaseLand (MODULE3): ground type 5 (drop-through).
void ground_tile_release_land(Sim& g, u16 di) {
    g.st.slots.player.motion_shift = 0;
    if (g.st.per_life.landing_block_timer != 0) set_player_airborne(g);
    else land_player_on_ground(g, di);
}

// GroundTileLandTraction1/2/3 (MODULE3): land, then MotionShift = n.
void ground_tile_land_traction(Sim& g, u16 di, u8 shift) {
    land_player_on_ground(g, di);
    g.st.slots.player.motion_shift = shift;
}

// CeilingTileHeadBump (MODULE3 cs:6680): head class 1.
void ceiling_tile_head_bump(Sim& g, u8& dh) {
    PlayerSlot& p = g.st.slots.player;
    if (p.vel_y != 0) {
        p.vel_y = 0;
        p.y = w16((p.y & 0xFFF0) + 0x10);
        return;
    }
    const u8 al = lo8(p.frame);
    if (al == 0x0A || al == 0x15) return;
    // quirk: CeilingPushPtr is never written (0): the record is the words at ds:0000 (X, image
    // 5651h) and ds:0002 (Y, 5756h), cell 7565h with the image values (physics-and-collision.md
    // 9, STATE_MAP.md CeilingPushPtr; the spec's 'KEYB.SQZ' reading of ds:0000 is superseded by
    // open question 1). A solid cell moves the X word by +-10h and leaves DH 00h / FFh.
    const u16 cell = make16(lo8(sar16(null_record_x(g), 4)), lo8(sar16(kNullRecordY, 4)));
    if ((side_class_of(g, map_at(g, cell)) & 1) == 0) return;
    u16 dx = 0x10;
    if ((side_class_of(g, map_at(g, w16(cell - 1))) & 1) == 0) dx = neg16(0x10);
    null_record_x(g) = w16(null_record_x(g) + dx);
    dh = hi8(dx);
}

// The handler of a SideTileHandlers / GroundTileHandlers / CeilingTileHandlers entry, DI = the
// cell; `dh` is the DH the caller's column scan consumes (only CeilingTileHeadBump writes it).
void run_tile_handler(Sim& g, TileHandler h, u16 di, u8& dh) {
    switch (h) {
    case TileHandler::SideTileWallImpactHandler: side_tile_wall_impact_handler(g, di); return;
    case TileHandler::SideTileBlockStop: block_player_horizontal(g); return;   // SideTileBlockStop
    case TileHandler::TriggerPlayerRespawn: trigger_player_respawn(g); return;
    case TileHandler::GroundTileSnapOrFall: ground_tile_snap_or_fall(g, di); return;
    case TileHandler::GroundTileLand: land_player_on_ground(g, di); return;   // GroundTileLand
    case TileHandler::GroundTileLandTraction1: ground_tile_land_traction(g, di, 1); return;
    case TileHandler::GroundTileLandTraction2: ground_tile_land_traction(g, di, 2); return;
    case TileHandler::GroundTileLandTraction3: ground_tile_land_traction(g, di, 3); return;
    case TileHandler::GroundTileReleaseLand: ground_tile_release_land(g, di); return;
    case TileHandler::CeilingTileNone: return;
    case TileHandler::CeilingTileHeadBump: ceiling_tile_head_bump(g, dh); return;
    }
}

// DispatchSideTileHandler (MODULE3 cs:5C8F): SideTileHandlers[class of the tile at `bx`]. DX is
// saved around the handler. quirk: classes 3..12 alias the ground and ceiling tables
// (physics-and-collision.md 8); shipped maps use 0..2.
void dispatch_side_tile_handler(Sim& g, u16 bx) {
    const u8 cls = side_class_of(g, map_at(g, bx));
    if (cls >= tables::kSideTileHandlers.size()) unreachable_quirk("side tile class past the aliased handler tables");
    u8 saved_dh = 0;
    run_tile_handler(g, tables::kSideTileHandlers[cls], bx, saved_dh);
}

// DispatchSideTileClass24 (MODULE3 cs:5CAB): only classes 2 and 4 call the side handler.
void dispatch_side_tile_class24(Sim& g, u16 bx) {
    const u8 cls = side_class_of(g, map_at(g, bx));
    if (cls != 4 && cls != 2) return;
    u8 saved_dh = 0;
    run_tile_handler(g, tables::kSideTileHandlers[cls], bx, saved_dh);
}

// UpdatePlayerTileContact (MODULE3 cs:5B87): foot cell `bx`; DX is not preserved (`dh`).
void update_player_tile_contact(Sim& g, u16 bx, u8& dh) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    if (s16(p.y) <= -1) {
        apply_air_motion_anim(g);
        s.per_life.airborne_flag = 0xFF;
        return;
    }
    const u16 di = w16(bx + 0x100);   // ground cell: the next map row
    const u8 tile = (s.level.map_rows > hi8(di)) ? map_at(g, di) : 0;   // rows >= MapRows: tile 0
    const u8 type = s.level.tables.ground_type_table[tile];
    if (s.session.bridge_dip_tile != di) bridge_dip_update(g, di);
    // quirk: types 7..9 alias CeilingTileHandlers; types >= 10 would read L5Projectile state
    // (physics-and-collision.md 7; not in shipped data)
    if (type >= tables::kGroundTileHandlers.size()) unreachable_quirk("ground type past the aliased handler tables");
    run_tile_handler(g, tables::kGroundTileHandlers[type], di, dh);

    // head: the cell above the foot
    if (bx < 0x100) return;
    const u16 cb = w16(bx - 0x100);
    if (s16(p.vel_y) > 0) return;
    const u8 above = map_at(g, cb);
    const u8 side_foot = side_class_of(g, map_at(g, bx));
    const u8 flags = s.level.tables.tile_flags_table[above];
    const u8 n = flags & assets::kTileFlagCeilingMask;
    // quirk: indices >= 3 would read L5Projectile state (physics-and-collision.md 9; not in data)
    if (n >= tables::kCeilingTileHandlers.size()) unreachable_quirk("ceiling index past CeilingTileHandlers");
    run_tile_handler(g, tables::kCeilingTileHandlers[n], cb, dh);
    if ((side_foot & 1) == 0) return;
    if (s16(p.y) <= 0) return;
    // corner push-out toward a free neighbour of the foot row, opposite to the motion first
    const i16 d = (s16(p.vel_x) > 0) ? -1 : 1;
    const u16 d1 = w16(cb + d);
    if (side_class_of(g, map_at(g, w16(d1 + 0x100))) == 0) {
        p.x = w16(p.x + 2 * d);
        dh = hi8(w16(2 * d));
    } else {
        const i16 dn = static_cast<i16>(-d);
        const u16 d2 = w16(d1 + dn + dn);
        if (side_class_of(g, map_at(g, w16(d2 + 0x100))) == 0) {
            p.x = w16(p.x + 2 * dn);
            dh = hi8(w16(2 * dn));
        } else {
            dh = hi8(w16(dn));   // both blocked: DX = -d
        }
    }
}

}  // namespace

// FrameHeights[(frame & 1FFFh) * 2] (ds:7191) as the original reads it.
u8 frame_height_as_read(const Sim& g, u16 frame) {
    const u16 index = frame & kFrameNumberMask;
    if (index < tables::kFrameMetrics.size()) return tables::kFrameMetrics[index].height;
    // quirk: past the table the read lands in later DATA. The ds:0000 frame 1651h (STATE_MAP.md
    // open question 1) reads 9E33h = LevelTemplate + 0C30h: byte +2 of template cell-change
    // record 51. Any frame whose height byte falls in the template's cell-change records is read
    // there; others are not reachable.
    constexpr u32 kFrameHeights = 0x7191;
    constexpr u32 kTemplateCellChanges = 0x9203 + (0x8C8D - 0x815E);
    const u32 addr = kFrameHeights + 2u * index;
    if (addr >= kTemplateCellChanges && addr < kTemplateCellChanges + 5u * assets::kCellChangeCount) {
        const u32 o = addr - kTemplateCellChanges;
        const assets::CellChange& c = g.st.level.block_template.cell_changes[o / 5];
        switch (o % 5) {
        case 0: return c.camouflage_tile;
        case 1: return c.saved_tile;
        case 2: return c.timer_flags;
        case 3: return lo8(c.cell);
        default: return hi8(c.cell);
        }
    }
    unreachable_quirk("FrameHeights read past the table outside the template cell-change records");
}

// UpdatePlayerCollision (MODULE3 cs:5A96).
void update_player_collision(Sim& g) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    const u16 row1 = w16(s16(sar16(p.y, 4)) - 1);
    const u16 ax = make16(hi8(row1), lo8(row1));   // xchg ah, al: the row as a map cell offset
    u8 dh = frame_height_as_read(g, p.frame);
    const u16 edge = (s16(p.vel_x) > 0) ? 9 : (s16(p.vel_x) < 0) ? neg16(9) : 0;

    // out of range: |row - CameraRow| > 11, |col - CameraCol| > 20 (unsigned after the abs),
    // LevelFlags bit 2 and PlayerY < CameraRow * 16, or PlayerY >= 0 and below MapRows + 1
    // c/player.c UpdatePlayerCollision: the view's rows (0Bh) and columns (14h).
    bool out = false;
    if (abs16(w16(sar16(p.y, 4) - s.camera.camera_row)) > s.view.geo.rows) out = true;
    if (!out && abs16(w16(sar16(p.x, 4) - s.camera.camera_col)) > s.view.geo.cols) out = true;
    if (!out && (s.live.header.level_flags & 4) != 0) {
        if (s16(p.y) < s16(w16(s.camera.camera_row << 4))) out = true;
    }
    if (!out && s16(p.y) >= 0) {
        if (s16(p.y) > s16(w16((s.level.map_rows + 1) << 4))) out = true;
    }
    if (out) {
        if (s.game.current_level == 0x0E) s.per_life.end_signal = 0xFF;
        else trigger_player_respawn(g);
    }

    s.per_life.airborne_flag = 0;
    update_player_tile_contact(g, w16(sar16(p.x, 4) + ax), dh);

    if (s.per_life.airborne_flag == 1) {
        if (s.per_life.player_on_platform == 0) {
            apply_air_motion_anim(g);
            if (s16(p.vel_y) > 0) s.per_life.fall_counter = static_cast<u8>(s.per_life.fall_counter + 1);
        } else {
            finish_player_landing(g);
            s.per_life.fall_counter = 0;
        }
    } else {
        s.per_life.fall_counter = 0;
    }

    if (s16(p.y) <= 0) return;
    const u16 cell = w16(sar16(w16(edge + p.x), 4) + ax);
    dispatch_side_tile_handler(g, cell);
    // the cells above, counted with DH as the tile contact left it (physics-and-collision.md 8)
    u16 bx = cell;
    for (;;) {
        if (bx < 0x100) break;
        bx = w16(bx - 0x100);
        if (dh <= 0x10) break;
        dh = static_cast<u8>(dh - 0x10);
        dispatch_side_tile_class24(g, bx);
    }
}

}  // namespace pre2
