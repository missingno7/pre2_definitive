// Triggers: GetPlayerTile (MODULE3 cs:549A), TryCaveTrigger (cs:52FE) and UpdateProximityTriggers
// (cs:53F6) of c/level.c. triggers.md 1..3, proximity-trap-residue.md 7, bosses.md 3.
#include <array>

#include "core/trap.hpp"
#include "game/effects.hpp"
#include "game/level.hpp"
#include "game/level_internal.hpp"
#include "game/objects.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/tables/level.hpp"

namespace pre2 {

// GetPlayerTile (MODULE3 cs:549A).
u16 get_player_tile(const Sim& g) {
    const u8 row = lo8(sar16(g.st.slots.player.y, 4));
    const u8 col = lo8(sar16(g.st.slots.player.x, 4));
    return make16(col, row);
}

// ---- TryCaveTrigger (MODULE3 cs:52FE) ------------------------------------------------------------

// Head, up to the ClearStaggeredBlocks call.
CaveTriggerHit try_cave_trigger_begin(Sim& g) {
    GameState& s = g.st;
    if (s.per_life.landing_block_timer == 0) return {};
    if (s.per_life.player_alt_mode_flag != 0) return {};
    const u16 dx = get_player_tile(g);
    for (u8 k = 0; k < assets::kCaveTriggerCount; ++k) {
        // quirk: an unused record (FFFFh) matches player cell (FFh, FFh) (triggers.md 2).
        if (s.live.cave_triggers[k].source_tile == dx) {
            note_camera_cut(g, CameraCut::Room);
            s.slots.player.vel_x = 0;
            s.slots.player.vel_y = 0;
            return CaveTriggerHit{true, k};
        }
    }
    return {};
}

// Body after ClearStaggeredBlocks, up to the RevealLevelColumns call.
void try_cave_trigger_finish(Sim& g, u8 index) {
    GameState& s = g.st;
    s.per_life.fine_scroll = 0;
    s.view.modern.fine_x = 0;   // the modern camera: the pan below is in whole columns
    const assets::CaveTrigger rec = s.live.cave_triggers[index];
    const u16 saved_limit = s.live.header.camera_right_limit_col;
    s.live.header.camera_right_limit_col = 0xEC;
    s.slots.player.x = static_cast<u16>(lo8(rec.dest) << 4);
    s.slots.player.y = static_cast<u16>(hi8(rec.dest) << 4);
    u8 tcol = lo8(rec.camera);
    u8 trow = hi8(rec.camera);
    if (s.view.variant) {
        // c/level.c TryCaveTrigger (variant): the arrival region is selected first and its camera
        // column clamped into that region (pre2_view_cave); the row target is clamped to the
        // view's last row. The pan crosses regions, so the camera interval temporarily includes
        // the departure column; the original's Y-then-X pan with its edge loads runs at every
        // step; then a full redraw is requested.
        ViewState& v = s.view;
        tcol = lo8(view_cave(g, rec.gate, tcol));
        const unsigned max_row = s.level.map_rows > v.geo.rows ? s.level.map_rows - v.geo.rows : 0;
        if (trow > max_row) trow = static_cast<u8>(max_row);
        const u16 min_col = v.camera_min_col;
        const u16 max_col = v.camera_max_col;
        if (v.camera_min_col > s.camera.camera_col) v.camera_min_col = s.camera.camera_col;
        if (v.camera_max_col < s.camera.camera_col) v.camera_max_col = s.camera.camera_col;
        while (lo8(s.camera.camera_row) != trow) {
            const bool at_limit = lo8(s.camera.camera_row) < trow ? scroll_view_down(g, 0x10) : scroll_view_up(g, 0x10);
            if (at_limit) unreachable_quirk("TryCaveTrigger: widescreen camera row target out of scroll range");
        }
        while (lo8(s.camera.camera_col) != tcol) {
            const bool at_limit = lo8(s.camera.camera_col) < tcol ? scroll_view_right(g) : scroll_view_left(g);
            if (at_limit) unreachable_quirk("TryCaveTrigger: widescreen camera column target out of the region's interval");
        }
        v.camera_min_col = min_col;
        v.camera_max_col = max_col;
        s.present.prev_camera_col = 0x55AA;   // PrevCameraCol: full redraw request
        s.camera.grid_dirty_flag = 1;
    }
    // The pan compares the low bytes of CameraRow / CameraCol and ignores the scroll's CF: a
    // target the scroll cannot reach makes the original loop forever.
    while (lo8(s.camera.camera_row) != trow) {
        const bool at_limit = lo8(s.camera.camera_row) < trow ? scroll_view_down(g, 0x10) : scroll_view_up(g, 0x10);
        if (at_limit) unreachable_quirk("TryCaveTrigger: camera row target out of scroll range (endless pan)");
    }
    while (lo8(s.camera.camera_col) != tcol) {
        const bool at_limit = lo8(s.camera.camera_col) < tcol ? scroll_view_right(g) : scroll_view_left(g);
        if (at_limit) unreachable_quirk("TryCaveTrigger: camera column target out of scroll range (endless pan)");
    }
    s.live.header.camera_right_limit_col = saved_limit;
    s.per_life.scroll_follow_gate = rec.gate;
    s.per_life.landing_block_timer = 0;
    if (s.game.current_level == 5) {
        s.live.header.level_flags = b8(s.live.header.level_flags & 1);
        s.level5.level5_hit_recoil = 0;
        s.level5.level5_hits_left = 5;
        s.level5.level5_phase = with_lo8(s.level5.level5_phase, 0);   // byte write
        s.level5.level5_part_c_frame = 0;
        s.level5.level5_part_a_pose = 1;
        s.level5.level5_part_b_pose = 0;
        s.level5.level5_step_timer = 0x6E;
        s.level5.level5_steps_left = 8;
        // 69h bytes FFh at 5570h: slots 91..96 lose their frames (identity rule (b)).
        for (unsigned i = 0; i < 6; ++i) {
            if (!s.slots.terrain[i].is_free()) bump_slot_generation(g, kSlotTerrain0 + i);
        }
        level5_fill_terrain_slots(s);
    }
    // The modern camera (project's own rule): a free arrival is placed by its controller before
    // the reveal; a locked room keeps the record's camera.
    if (rec.gate == 0) seed_modern_camera(g);
    redraw_overlay_tiles(g);
    copy_ring_window_to_page(g);
    update_terrain_entities(g);
    build_effect_draw_list(g);
    update_objects(g);
    draw_sprite_objects(g);
}

// The rest of the cave frame after its DrawSpriteObjects (split for the observer's nested-frame
// point, which the reference takes right after the sprite pass: level.c TryCaveTrigger).
void try_cave_trigger_finish_tail(Sim& g) {
    draw_foreground_over_sprites(g);
    update_fireflies(g);
    update_wind_and_flakes(g);
}

// ---- UpdateProximityTriggers (MODULE3 cs:53F6) -----------------------------------------------------

namespace {

// Byte j of the vacated-row fill read at bank offset cursor + j (proximity-trap-residue.md 7.2,
// 7.3: decision D1, explicit fill tables). The cursor is always FFFFh - (k - 1) * cols at step k
// (ResetLevelState restores the template's FFFFh after SavePristineTriggerRows wrote the real
// one), so the step number is recovered from it.
u8 trap_fill_byte(const Sim& g, u16 cursor, u8 cols, unsigned j) {
    const unsigned back = static_cast<u16>(0xFFFF - cursor);
    if (cols == 0 || back % cols != 0) {
        unreachable_quirk("UpdateProximityTriggers: bank cursor not FFFFh-derived (fill outside the D1 tables)");
    }
    const unsigned step = back / cols + 1;   // k = 1..
    switch (g.st.level.loaded_level) {
    case 8:
        if (cols == 2) return tables::kTrapFillLevel8Width2[step == 1 ? 0 : 1][j];
        if (cols == 4) return tables::kTrapFillLevel8Width4[step == 1 ? 0 : 1][j];
        break;
    case 0x0D:
        if (cols == 4 && step <= tables::kTrapFillLevel13Width4.size()) return tables::kTrapFillLevel13Width4[step - 1][j];
        break;
    default:
        break;
    }
    unreachable_quirk("UpdateProximityTriggers: trap shape outside the shipped fill tables");
}

}  // namespace

void update_proximity_triggers(Sim& g) {
    GameState& s = g.st;
    const u16 dx = get_player_tile(g);
    for (assets::ProximityTrigger& r : s.live.proximity_triggers) {
        const u16 w = r.state;
        if (w == assets::kProximityIdle) continue;
        if (w == assets::kProximityFired) {
            s.per_life.shake_magnitude = 7;
            if ((lo8(s.per_life.sprite_pass_counter) & 3) != 0) continue;
            std::array<u8, kMapBytes>& map = s.level.map;
            const u8 cols = r.cols;
            u8 rows = r.rows;
            u16 di = w16(r.map_offset - 0x100);
            // The block moves up one row: top to bottom, left to right, each cell takes the cell
            // below and is redrawn if visible.
            do {
                u8 n = cols;
                do {
                    const u8 t = map[w16(di + 0x100)];
                    if (map[di] != t) {
                        map[di] = t;
                        note_map_cell_changed(g, di);
                    }
                    redraw_tile_if_visible(g, t, di);
                    di = w16(di + 1);
                    n = b8(n - 1);
                } while (n != 0);
                di = w16(di - cols + 0x100);
                rows = b8(rows - 1);
            } while (rows != 0);
            r.map_offset = w16(r.map_offset - 0x100);
            // The vacated row: `cols` bytes read at NextFreeSegment:[+6], the offset wrapping.
            const u16 bx = r.bank_cursor;
            u8 n = cols;
            unsigned j = 0;
            do {
                if (!g.cfg.trap_fill_bugfix) {   // D1 enhanced mode: the vacated cell keeps its tile
                    const u8 v = trap_fill_byte(g, bx, cols, j);
                    if (map[di] != v) {
                        map[di] = v;
                        note_map_cell_changed(g, di);
                    }
                    redraw_tile_if_visible(g, v, di);
                }
                di = w16(di + 1);
                ++j;
                n = b8(n - 1);
            } while (n != 0);
            r.bank_cursor = w16(r.bank_cursor - sx8(cols));
            r.steps = b8(r.steps - 1);
            if (r.steps == 0) r.state = assets::kProximityIdle;
            continue;
        }
        const u16 dist = neg16(w16(w - dx));
        if (dist <= 8) {
            r.state = assets::kProximityFired;
            s.per_life.shake_magnitude = 7;
        }
    }
}

}  // namespace pre2
