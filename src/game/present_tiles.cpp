// Present: the displayed tile grid (recon c/render.c cs:3080..3B77, c/level.c EnterLevelView,
// c/player.c RedrawTileIfVisible, c/objects.c DrawLevel9Panel's picture) and the foreground pass.
//
// The original keeps a 20x12 ring of 16x16 tiles in video memory (3F40h, 640 bytes per tile row)
// and only repaints the cells a routine touches. Here the ring is PresentState::ring, a grid of
// TilePaint records indexed like the original's ring; a VRAM offset 3F40h + 640 * r + 2 * c is
// ring cell (r, c). RingTileOffset is always 3F40h + 2 * ColumnRing + 640 * RowRing, so every
// "di from RingTileOffset with the 5D40h / column wraps" walk becomes ring row (RowRing + k) mod 12
// and ring column (ColumnRing + i) mod 20.
#include <algorithm>
#include <cstring>

#include "game/level.hpp"
#include "game/present.hpp"
#include "game/present_internal.hpp"
#include "game/view.hpp"

namespace pre2 {

using namespace present_detail;

namespace {

constexpr u16 kRingRowBytes = 0x280;    // one tile row of the ring / of a page: 16 lines of 40 bytes
constexpr u16 kTileRowStep = 0x258;     // the row step of the 20-tile walks after +2 per tile

TilePaint& ring_cell(Sim& g, unsigned ring_row, unsigned ring_col) {
    return g.st.present.ring[ring_row * kRingColumns + ring_col];
}

// RestoreTileBackdrop (cs:3328): the 16x16 backdrop patch at BackdropCursor - 40 * FineScroll
// (relative to the backdrop at 7E80h, not wrapped) into the cell. Recorded as the backdrop pixel at
// the cell's top-left: the byte offset rel -> row floor(rel / 40), column (rel mod 40) * 8.
void restore_tile_backdrop(Sim& g, TilePaint& p) {
    const u16 src = w16(g.st.present.backdrop_cursor - 0x28 * g.st.per_life.fine_scroll);
    const int rel = s16(src);
    int row = rel / 40;
    if (rel - row * 40 < 0) --row;
    p.valid = true;
    p.tile = 0;
    p.tile_class = 1;
    p.backdrop_x = static_cast<i16>((rel - row * 40) * 8);
    p.backdrop_y = static_cast<i16>(row);
}

// or_tile_flags (render.c): the three per-tile tables OR-ed into the frame flags.
void or_tile_flags(Sim& g, u8 t) {
    GameState& s = g.st;
    s.camera.anim_visible_flag = static_cast<u8>(s.camera.anim_visible_flag | s.level.anim_tile_flags[t]);
    s.present.visible_tile_flags = static_cast<u8>(s.present.visible_tile_flags | s.level.tables.tile_flags_table[t]);
    s.camera.grid_dirty_flag = static_cast<u8>(s.camera.grid_dirty_flag | s.level.tile_class_table[t]);
}

// The widescreen simulation's tile summaries (c/render.c, pre2_view.variant): the cell
// (x, y) of the view outside the original 20x12 ring takes part in the frame flags when it lies
// in the map and in the region.
bool wide_summary_cell(const Sim& g, unsigned x, unsigned y) {
    return x < 256 && y < g.st.level.map_rows && view_candidate(g, static_cast<u16>(x * 16), static_cast<u16>(y * 16));
}

// Whether map cell (col, row) lies in the original 20x12 ring window at the camera: the ring
// models exactly that window, so the widescreen simulation paints only those cells into it.
bool in_ring_window(const GameState& s, u8 col, u8 row) {
    return b8(col - lo8(s.camera.camera_col)) < kRingColumns && b8(row - lo8(s.camera.camera_row)) < kRingRows;
}

// DrawTileRow (cs:348D): 20 tiles of the map from cell `map` into ring row RowRing (di0 = 0) or
// RowRing + 11 (di0 = 1B80h), from ring column ColumnRing on. BackdropCursor = di0, +2 per tile.
void draw_tile_row(Sim& g, u16 map, u16 di0) {
    PresentState& ps = g.st.present;
    ps.backdrop_cursor = di0;
    const unsigned ring_row = (ps.row_ring + di0 / kRingRowBytes) % kRingRows;
    u16 si = map;
    for (unsigned k = 0; k < 0x14; ++k) {
        const u8 t = g.st.level.map[si];
        si = w16(si + 1);
        or_tile_flags(g, t);
        blit_tile_cell(g, ring_row, (ps.column_ring + k) % kRingColumns, t);
        ps.backdrop_cursor = w16(ps.backdrop_cursor + 2);
    }
    // c/render.c DrawTileRow (variant): the row's columns beyond the ring.
    if (g.st.view.variant) {
        for (unsigned col = kRingColumns; col < g.st.view.geo.cols; ++col) {
            const unsigned x = lo8(map) + col, y = hi8(map);
            if (wide_summary_cell(g, x, y)) or_tile_flags(g, g.st.level.map[y * 256 + x]);
        }
    }
}

// DrawTileColumn (cs:350C): 12 tiles of the map column from cell `map` down into ring column
// ColumnRing + col, from ring row RowRing on.
void draw_tile_column(Sim& g, u16 map, u16 col) {
    PresentState& ps = g.st.present;
    // quirk: BackdropCursor = 7E80h + col, the column is not doubled into a byte offset as
    // DrawTileRow does (render.c DrawTileColumn); +40h per tile.
    ps.backdrop_cursor = col;
    const unsigned ring_col = (col + ps.column_ring) % kRingColumns;
    u16 si = map;
    for (unsigned k = 0; k < 0x0C; ++k) {
        const u8 t = g.st.level.map[si];
        or_tile_flags(g, t);
        blit_tile_cell(g, (ps.row_ring + k) % kRingRows, ring_col, t);
        ps.backdrop_cursor = w16(ps.backdrop_cursor + 0x40);
        si = w16(si + 0x100);
    }
}

// The map cell of the view's top-left tile as the original packs it (byte reads of CameraRow /
// CameraCol).
u16 camera_cell(const GameState& s) { return make16(lo8(s.camera.camera_col), lo8(s.camera.camera_row)); }

// DrawForegroundTile (cs:37F7): one foreground tile of map cell `cell` (tile `tile`) onto
// DrawPage when its destination lies in rows 0..159 of the page.
void draw_foreground_tile(Sim& g, u16 cell, u8 tile) {
    const GameState& s = g.st;
    const u8 row = b8(hi8(cell) - lo8(s.camera.camera_row));
    const u8 col = b8(lo8(cell) - lo8(s.camera.camera_col));
    // The destination relative to DrawPage (16-bit, as the original adds DrawPage and compares
    // with DrawPage and DrawPage + 1900h; neither page is near the top of the segment, so the
    // test is the relative offset below 1900h).
    u16 rel = w16(row * 4 * 0xA0 + col * 2);
    rel = w16(rel - 0x28 * s.per_life.fine_scroll);
    if (rel >= 0x1900) return;
    ForegroundTile f;
    f.column = lo8(cell);
    f.row = hi8(cell);
    f.tile = tile;
    push_or_trap(composing(g).game.foreground, f, "DrawForegroundTile: more foreground tiles than Scene capacity");
}

}  // namespace

namespace present_detail {

// BlitTileCell (cs:3100) / BlitTileToVram (cs:3084).
void blit_tile_cell(Sim& g, unsigned ring_row, unsigned ring_col, u8 tile) {
    TilePaint& p = ring_cell(g, ring_row, ring_col);
    const u8 cls = g.st.level.tile_class_table[tile];
    if (cls == 0) {
        p.valid = true;
        p.tile = tile;
        p.tile_class = 0;
        return;
    }
    restore_tile_backdrop(g, p);
    if (cls == 1) return;
    p.tile = tile;          // masked: the backdrop origin of the restore is kept
    p.tile_class = cls;
}

std::shared_ptr<const MapSnapshot> refresh_map_snapshot(Sim& g) {
    PresentState& ps = g.st.present;
    const LevelState& lv = g.st.level;
    const int rows = lv.map_rows;
    const MapSnapshot* old = ps.map_snapshot.get();
    const bool same_shape = old != nullptr && old->rows == rows;
    auto row_same = [&](int r) {
        return same_shape && !ps.map_row_marked[static_cast<std::size_t>(r)] &&
               std::memcmp(old->row[static_cast<std::size_t>(r)]->data(), &lv.map[static_cast<std::size_t>(r) << 8], 256) == 0;
    };
    bool changed = !same_shape;
    for (int r = 0; r < rows && !changed; ++r) changed = !row_same(r);
    if (changed) {
        auto snap = std::make_shared<MapSnapshot>();
        snap->rows = rows;
        snap->row.resize(static_cast<std::size_t>(rows));
        for (int r = 0; r < rows; ++r) {
            const std::size_t i = static_cast<std::size_t>(r);
            if (row_same(r)) {
                snap->row[i] = old->row[i];
            } else {
                auto row = std::make_shared<MapSnapshot::Row>();
                std::memcpy(row->data(), &lv.map[i << 8], 256);
                snap->row[i] = std::move(row);
            }
        }
        ps.map_snapshot = std::move(snap);
    }
    ps.map_row_marked.fill(false);
    return ps.map_snapshot;
}

}  // namespace present_detail

// ScrollViewUp (cs:3363).
bool scroll_view_up(Sim& g, u8 fine_step) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    if (s.camera.camera_row == 0) return true;
    ps.scroll_anim_counter = b8(ps.scroll_anim_counter + 1);
    s.per_life.fine_scroll = b8(s.per_life.fine_scroll - fine_step);
    if (s.per_life.fine_scroll & 0x80) {
        s.per_life.fine_scroll = b8(s.per_life.fine_scroll + 0x10);
        s.camera.camera_row = w16(s.camera.camera_row - 1);
        u16 ax = w16(ps.row_ring - 1);
        if (s16(ax) < 0) ax = 0x0B;
        ps.row_ring = ax;
        draw_tile_row(g, camera_cell(s), 0);
    }
    return false;
}

// ScrollViewDown's limit row (cs:33AD).
u16 scroll_down_limit_row(const Sim& g) {
    const GameState& s = g.st;
    const u16 rows = s.view.geo.rows;
    // c/render.c ScrollViewDown (variant): the view's rows, never below row 0.
    return s.view.variant ? static_cast<u16>(s.level.map_rows > rows ? s.level.map_rows - rows : 0) : w16(s.level.map_rows - 0x0B);
}

// ScrollViewRight's limit column (cs:3435): CameraRightLimitCol while the player's column is at
// most 20 beyond it (signed), else ECh.
u16 scroll_right_limit_col(const Sim& g) {
    const GameState& s = g.st;
    // c/render.c ScrollViewRight (variant): the region's camera maximum replaces the
    // conditional header / ECh limit.
    if (s.view.variant) return s.view.camera_max_col;
    const u16 ax = w16(sar16(s.slots.player.x, 4) - 0x14);
    const u16 limit = s.live.header.camera_right_limit_col;
    return s16(limit) >= s16(ax) ? limit : u16{0xEC};
}

// ScrollViewDown (cs:33AD).
bool scroll_view_down(Sim& g, u8 fine_step) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    const u16 lim = scroll_down_limit_row(g);
    if (s.camera.camera_row >= lim) return true;
    ps.scroll_anim_counter = b8(ps.scroll_anim_counter + 1);
    s.per_life.fine_scroll = b8(s.per_life.fine_scroll + fine_step);
    if (s.per_life.fine_scroll < 0x10) return false;
    s.per_life.fine_scroll = b8(s.per_life.fine_scroll - 0x10);
    s.camera.camera_row = w16(s.camera.camera_row + 1);
    if (s.camera.camera_row >= lim) s.per_life.fine_scroll = 0;
    u16 ax = w16(ps.row_ring + 1);
    if (ax >= 0x0C) ax = 0;
    ps.row_ring = ax;
    draw_tile_row(g, w16(camera_cell(s) + 0x0B00), 0x1B80);
    return false;
}

// ScrollViewLeft (cs:3414).
bool scroll_view_left(Sim& g) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    // c/render.c ScrollViewLeft (variant): the region's camera minimum (camera_left_limit_col:
    // 0 for the original camera).
    if (s.camera.camera_col <= camera_left_limit_col(g)) return true;
    s.camera.camera_col = w16(s.camera.camera_col - 1);
    u16 ax = w16(ps.column_ring - 1);
    if (s16(ax) < 0) ax = 0x13;
    ps.column_ring = ax;
    draw_tile_column(g, camera_cell(s), 0);
    return false;
}

// ScrollViewRight (cs:3435).
bool scroll_view_right(Sim& g) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    if (s.camera.camera_col >= scroll_right_limit_col(g)) return true;
    const u16 di = 0x13;
    s.camera.camera_col = w16(s.camera.camera_col + 1);
    u16 ax = w16(ps.column_ring + 1);
    if (ax >= 0x14) ax = 0;
    ps.column_ring = ax;
    draw_tile_column(g, w16(camera_cell(s) + di), di);
    // c/render.c ScrollViewRight (variant): the view's new right column joins the summaries.
    if (s.view.variant) {
        const unsigned x = s.camera.camera_col + s.view.geo.cols - 1u;
        for (unsigned row = 0; row < s.view.geo.summary_rows; ++row) {
            const unsigned y = s.camera.camera_row + row;
            if (wide_summary_cell(g, x, y)) or_tile_flags(g, s.level.map[y * 256 + x]);
        }
    }
    return false;
}

// RedrawOverlayTiles (cs:35A1).
void redraw_overlay_tiles(Sim& g) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    if (ps.scroll_anim_counter == 0) {
        const u16 cc = s.camera.camera_col;
        const u16 pc = ps.prev_camera_col;
        ps.prev_camera_col = cc;
        if (pc == cc) {
            const u16 cr = s.camera.camera_row;
            const u16 pr = ps.prev_camera_row;
            ps.prev_camera_row = cr;
            if (pr == cr) return;
        }
    }
    if (ps.scroll_anim_counter == 0 && s.camera.grid_dirty_flag == 0) return;

    s.camera.grid_dirty_flag = 0;
    ps.scroll_anim_counter = 0;
    ps.visible_tile_flags = 0;
    const bool wide = s.view.variant;
    if (wide) {
        // c/render.c RedrawOverlayTiles (variant): the summaries over the whole view; the ring
        // below is repainted as presentation bookkeeping only.
        for (unsigned row = 0; row < s.view.geo.summary_rows; ++row) {
            for (unsigned col = 0; col < s.view.geo.cols; ++col) {
                const unsigned x = s.camera.camera_col + col, y = s.camera.camera_row + row;
                if (!wide_summary_cell(g, x, y)) continue;
                const u8 t = s.level.map[y * 256 + x];
                ps.visible_tile_flags = static_cast<u8>(ps.visible_tile_flags | s.level.tables.tile_flags_table[t]);
                if (s.level.tile_class_table[t] >= 1) s.camera.grid_dirty_flag = 1;
            }
        }
    }
    const u8 wide_flags = ps.visible_tile_flags;
    const u8 wide_dirty = s.camera.grid_dirty_flag;
    u16 si = camera_cell(s);
    ps.backdrop_cursor = 0;
    for (unsigned row = 0; row < 12; ++row) {
        for (unsigned col = 0; col < 20; ++col) {
            const u8 t = s.level.map[si];
            ps.visible_tile_flags = static_cast<u8>(ps.visible_tile_flags | s.level.tables.tile_flags_table[t]);
            if (s.level.tile_class_table[t] >= 1) {
                s.camera.grid_dirty_flag = 1;
                blit_tile_cell(g, (ps.row_ring + row) % kRingRows, (ps.column_ring + col) % kRingColumns, t);
            }
            ps.backdrop_cursor = w16(ps.backdrop_cursor + 2);
            si = w16(si + 1);
        }
        ps.backdrop_cursor = w16(ps.backdrop_cursor + kTileRowStep);
        si = w16(si + 0xEC);
    }
    if (wide) {
        ps.visible_tile_flags = wide_flags;
        s.camera.grid_dirty_flag = wide_dirty;
    }
}

// AnimateTiles (cs:3668).
void animate_tiles(Sim& g) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    if (s.camera.anim_visible_flag == 0) return;
    u8 gate = 3;
    if (s.per_life.snow_wind >= 0x14) gate = 1;
    s.per_life.anim_tick_counter = b8(s.per_life.anim_tick_counter + 1);
    if (s.per_life.anim_tick_counter & gate) return;
    // inc ah of AnimRemapPtr; 6988h (past the third table) goes back by 300h.
    u8 phase = static_cast<u8>(s.session.anim_remap_ptr.index + 1);
    if (phase == AnimPhaseRef::kPhaseCount) phase = 0;
    s.session.anim_remap_ptr.index = phase;
    ps.visible_tile_flags = 0;
    s.camera.anim_visible_flag = 0;
    const bool wide = s.view.variant;
    if (wide) {
        // c/render.c AnimateTiles (variant): the summaries over the view's rows and columns; the
        // ring below is repainted as presentation bookkeeping only.
        for (unsigned row = 0; row < s.view.geo.rows; ++row) {
            for (unsigned col = 0; col < s.view.geo.cols; ++col) {
                const unsigned x = s.camera.camera_col + col, y = s.camera.camera_row + row;
                if (!wide_summary_cell(g, x, y)) continue;
                const u8 t = s.level.map[y * 256 + x];
                ps.visible_tile_flags = static_cast<u8>(ps.visible_tile_flags | s.level.tables.tile_flags_table[t]);
                if (s.level.anim_tile_flags[t] != 0) s.camera.anim_visible_flag = 1;
            }
        }
    }
    const u8 wide_flags = ps.visible_tile_flags;
    const u8 wide_anim = s.camera.anim_visible_flag;
    u16 si = camera_cell(s);
    // quirk: BackdropCursor is not set here: a class >= 1 animated tile restores the backdrop
    // from whatever the last row/column/overlay draw left in it (render.c AnimateTiles). Only 11
    // of the 12 ring rows are redrawn.
    for (unsigned row = 0; row < 11; ++row) {
        for (unsigned col = 0; col < 20; ++col) {
            const u8 t = s.level.map[si];
            ps.visible_tile_flags = static_cast<u8>(ps.visible_tile_flags | s.level.tables.tile_flags_table[t]);
            if (s.level.anim_tile_flags[t] != 0) {
                s.camera.anim_visible_flag = 1;
                const u8 remapped = s.level.anim_phase_tables[s.session.anim_remap_ptr.index][t];
                blit_tile_cell(g, (ps.row_ring + row) % kRingRows, (ps.column_ring + col) % kRingColumns, remapped);
            }
            si = w16(si + 1);
        }
        si = w16(si + 0xEC);
    }
    if (wide) {
        ps.visible_tile_flags = wide_flags;
        s.camera.anim_visible_flag = wide_anim;
    }
}

// CopyRingWindowToPage (cs:3A27): the composing image becomes a World image of the ring window.
void copy_ring_window_to_page(Sim& g) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    ps.shake_offset_bytes = w16(0x28 * lo8(s.per_life.shake_rows));

    PresentImage& img = composing(g);
    img.transition = Transition{};
    GameplayScene& gs = img.game;
    gs.surface = Surface::World;
    gs.sprites.clear();
    gs.dots.clear();
    gs.foreground.clear();
    gs.panel.clear();
    gs.camera_x = static_cast<i32>(s.camera.camera_col) * 16 + s.view.modern.fine_x;
    gs.camera_y = static_cast<i32>(s.camera.camera_row) * 16 + s.per_life.fine_scroll;
    gs.fine_scroll = s.per_life.fine_scroll;
    gs.shake_rows = s16(s.per_life.shake_rows);
    gs.view_width = s.view.geo.width_px;
    gs.view_height = kViewHeight;
    gs.camera_cut = ps.pending_cut[ps.composing];
    ps.pending_cut[ps.composing] = CameraCut::None;
    gs.level_flags = s.live.header.level_flags;
    gs.room = s.per_life.scroll_follow_gate;
    gs.camera_limit_column = s.live.header.camera_right_limit_col;
    gs.camera_limit_row = s.level.map_rows > 11 ? static_cast<u16>(s.level.map_rows - 11) : 0;
    gs.modern = s.view.modern.active ? s.view.modern.view : ModernCameraView{};
    gs.foreground_enabled = g.cfg.foreground_tiles;
    gs.map = refresh_map_snapshot(g);
    gs.anim_phase = s.session.anim_remap_ptr.index;
    // A view wider than the ring is drawn from the map and the animation phase: the ring's
    // paints (edge loads not yet animated, restored backdrop origins) cover only its left 20
    // columns.
    const bool ring_window = gs.view_width == kViewWidth;
    for (unsigned r = 0; r < kRingRows; ++r)
        for (unsigned c = 0; c < kRingColumns; ++c)
            gs.paints[r * kRingColumns + c] =
                ring_window ? ring_cell(g, (ps.row_ring + r) % kRingRows, (ps.column_ring + c) % kRingColumns) : TilePaint{};
}

// RedrawTileIfVisible (cs:653D, player.c).
bool redraw_tile_if_visible(Sim& g, u8 tile, u16 cell) {
    GameState& s = g.st;
    const u8 dl = b8(lo8(cell) - lo8(s.camera.camera_col));
    const u8 dh = b8(hi8(cell) - lo8(s.camera.camera_row));
    // c/player.c RedrawTileIfVisible (variant): the view's columns and summary rows.
    if (dl >= s.view.geo.cols || dh >= s.view.geo.summary_rows) return true;
    // OptionVByte >= 3 (VGA, the reference): offset 640 * (row mod 12) + 2 * (col mod 20). The
    // widescreen simulation paints only the ring's own window (presentation bookkeeping).
    if (!s.view.variant || in_ring_window(s, lo8(cell), hi8(cell))) blit_tile_to_ring(g, tile, cell);
    s.camera.anim_visible_flag = 1;
    return false;
}

// BlitTileToRing (cs:3B77 / 3080h).
void blit_tile_to_ring(Sim& g, u8 tile, u16 cell) {
    blit_tile_cell(g, hi8(cell) % kRingRows, lo8(cell) % kRingColumns, tile);
}

// DrawLevel9Panel (cs:6C0D, objects.c): the picture half.
void record_level9_panel(Sim& g, u8 glyph) {
    u16 bx = w16(glyph * 6 + 0x14);
    for (unsigned r = 0; r < 7; ++r) {
        for (unsigned c = 0; c < 6; ++c) {
            TilePaint& p = ring_cell(g, r, 12 + c);
            p.valid = true;
            p.tile = g.st.level.map[bx];
            p.tile_class = 0;
            bx = w16(bx + 1);
        }
        bx = w16(bx + 0xFA);
    }
}

// EnterLevelView (cs:3AF2), the body between ClearStaggeredBlocks and RevealLevelColumns.
void enter_level_view(Sim& g) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    note_camera_cut(g, CameraCut::Respawn);
    s.camera.camera_col = 0;
    s.camera.camera_row = 0;
    s.view.modern.fine_x = 0;
    refresh_view(g);   // c/level.c EnterLevelView: the region at the new camera
    ps.column_ring = 0;
    ps.row_ring = 0;
    ps.ring.fill(TilePaint{});
    u16 si = 0;
    for (unsigned row = 0; row < 0x0C; ++row) {
        for (unsigned col = 0; col < 0x14; ++col) {
            // BlitTileToVram without or_tile_flags; BackdropCursor is the stale value.
            blit_tile_cell(g, row, col, s.level.map[si]);
            si = w16(si + 1);
        }
        si = w16(si + 0xEC);
    }
    // The modern camera: the fixed step seeds its controller (the camera placed, no glide); the
    // entry pan is the original camera's (project's own rule: skipped).
    do {
        update_camera_fixed_step(g);
    } while ((s.per_life.v_scroll_active | s.per_life.h_scroll_dir) != 0);
    if (!(s.live.header.level_flags & 2) && !s.view.modern.active) {
        // c/level.c EnterLevelView (variant): the threshold and the pan are half the view.
        const u16 ax = w16(sar16(s.slots.player.x, 4) - s.camera.camera_col);
        if (ax >= s.view.geo.entry_pan_threshold) {
            for (unsigned k = 0; k < s.view.geo.entry_pan_tiles; ++k) scroll_view_right(g);
        }
    }
    s.camera.grid_dirty_flag = 1;
    ps.prev_camera_col = 0x55AA;
    redraw_overlay_tiles(g);
    copy_ring_window_to_page(g);
}

// DrawForegroundOverSprites (cs:3721).
void draw_foreground_over_sprites(Sim& g) {
    GameState& s = g.st;
    if (!g.cfg.foreground_tiles) return;               // OptionBits bit 1 (FRONT.SQZ loaded)
    if (!(s.present.visible_tile_flags & 0x40)) return;
    const auto& map = s.level.map;
    const auto& flags = s.level.tables.tile_flags_table;
    if (s.view.variant) {
        // c/render.c DrawForegroundOverSprites (variant): every foreground tile of the view's
        // rows and columns, as world cells (the wide renderer draws them over the sprites).
        for (unsigned row = 0; row < s.view.geo.rows; ++row) {
            for (unsigned col = 0; col < s.view.geo.cols; ++col) {
                const unsigned x = s.camera.camera_col + col, y = s.camera.camera_row + row;
                if (!wide_summary_cell(g, x, y)) continue;
                const u8 t = map[y * 256 + x];
                if (!(flags[t] & 0x40)) continue;
                ForegroundTile f;
                f.column = static_cast<u8>(x);
                f.row = static_cast<u8>(y);
                f.tile = t;
                push_or_trap(composing(g).game.foreground, f, "DrawForegroundOverSprites: more foreground tiles than Scene capacity");
            }
        }
        return;
    }
    for (unsigned slot = 0; slot < kSlotCount; ++slot) {
        const SlotHeader& h = s.slots.header(slot);
        const u16 bx = h.frame;
        if (bx == 0xFFFF) continue;
        if (!(bx & kFrameDrawn)) continue;
        u16 a = sar16(h.y, 4);
        a = w16(a - 1);
        a = make16(hi8(a), lo8(a));                    // xchg al, ah
        u16 di = sar16(h.x, 4);
        di = w16(di + a);
        u8 ch = b8(hi8(di) - lo8(s.camera.camera_row));
        const u8 cl = b8(lo8(di) - lo8(s.camera.camera_col));
        int dx = 3;
        if (lo8(h.y) & 0x0F) {
            di = w16(di + 0x100);
            ch = b8(ch + 1);
            ++dx;
        }
        do {
            if (ch < 0x0B) {
                ch = b8(ch - 1);
                if (s8(cl) >= 2) {
                    const u8 t = map[w16(di - 2)];
                    if (flags[t] & 0x40) draw_foreground_tile(g, w16(di - 2), t);
                }
                if (s8(cl) >= 1) {
                    const u8 t = map[w16(di - 1)];
                    if (flags[t] & 0x40) draw_foreground_tile(g, w16(di - 1), t);
                }
                if (s8(cl) >= 0 && s8(cl) < 0x14) {
                    const u8 t = map[di];
                    if (flags[t] & 0x40) draw_foreground_tile(g, di, t);
                }
                if (s8(cl) < 0x13 && s8(cl) >= -1) {
                    const u8 t = map[w16(di + 1)];
                    if (flags[t] & 0x40) draw_foreground_tile(g, w16(di + 1), t);
                }
            }
            di = w16(di - 0x100);
            --dx;
        } while (dx != 0);
    }
}

void note_map_cell_changed(Sim& g, u16 cell) { g.st.present.map_row_marked[hi8(cell)] = true; }

}  // namespace pre2
