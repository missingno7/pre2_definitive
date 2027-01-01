// Present: the displayed tile grid (recon c/render.c, c/level.c EnterLevelView, c/player.c
// RedrawTileIfVisible, c/objects.c DrawLevel9Panel's picture) and the foreground pass.
//
// The original keeps the view's tiles in a 20x12 ring of 16x16 tiles and repaints only the cells a
// routine touches: a scroll paints the new edge row or column, animation and the overlay redraw
// repaint the tiles that need it. Here the ring is PresentState::ring, a grid of TilePaint records;
// view cell (row, col) is ring cell ((RowRing + row) mod 12, (ColumnRing + col) mod 20).
//
// BackdropCursor follows the original's tile walks: the byte offset of the tile being painted in a
// page of 40 bytes per line (a tile is 2 bytes wide and 16 lines high). A tile of class 1 or more
// shows the backdrop picture at that offset, so where a walk leaves the cursor is visible state.
#include <algorithm>
#include <cstring>

#include "game/level.hpp"
#include "game/levels.hpp"
#include "game/present.hpp"
#include "game/present_internal.hpp"
#include "game/view.hpp"

namespace pre2 {

using namespace present_detail;

namespace {

constexpr int kPageBytesPerLine = 40;
constexpr u16 kTileBytes = 2;                     // a tile's width in page bytes
constexpr u16 kRingRowBytes = 16 * 40;            // a tile row: 16 lines of 40 bytes
constexpr u16 kColumnWalkStep = 64;               // DrawTileColumn's cursor step (see draw_tile_column)
constexpr unsigned kRingBottomRow = kRingRows - 1;
constexpr unsigned kRingRightColumn = kRingColumns - 1;
constexpr u16 kFarRightLimitCol = 256 - kViewColumns;   // the last camera column of the map (236)
constexpr u16 kForegroundPageLimit = 160 * 40;    // foreground tiles start in the first 160 lines
constexpr u16 kStrongWind = 20;                   // tiles animate twice as fast from this wind on
TilePaint& ring_cell(Sim& g, unsigned ring_row, unsigned ring_col) {
    return g.st.present.ring[ring_row * kRingColumns + ring_col];
}

// The ring position one step before / after `index` in a ring of `size`.
u16 ring_previous(u16 index, std::size_t size) { return index == 0 ? static_cast<u16>(size - 1) : static_cast<u16>(index - 1); }
u16 ring_next(u16 index, std::size_t size) { return index + 1u >= size ? u16{0} : static_cast<u16>(index + 1); }

// Original: RestoreTileBackdrop. The cell shows the 16x16 backdrop patch at BackdropCursor - 40 *
// FineScroll bytes into the backdrop picture (signed, not wrapped). Recorded as the backdrop pixel
// at the cell's top-left: line floor(offset / 40), x (offset mod 40) * 8.
void restore_tile_backdrop(Sim& g, TilePaint& p) {
    p.minotaur_panel = false;
    const int offset = static_cast<i16>(g.st.present.backdrop_cursor - kPageBytesPerLine * g.st.per_life.follow.fine_scroll);
    int line = offset / kPageBytesPerLine;
    if (offset - line * kPageBytesPerLine < 0) --line;
    p.valid = true;
    p.tile = 0;
    p.tile_class = 1;
    p.backdrop_x = static_cast<i16>((offset - line * kPageBytesPerLine) * 8);
    p.backdrop_y = static_cast<i16>(line);
}

// or_tile_flags (render.c): a tile entering the view adds to the frame's summaries: an animated
// tile is visible, the tile flags seen (foreground), the overlay needs a redraw (its class).
void or_tile_flags(Sim& g, u8 t) {
    GameState& s = g.st;
    s.present.animated_tiles_in_view = static_cast<u8>(s.present.animated_tiles_in_view | s.level.anim_tile_flags[t]);
    s.present.visible_tile_flags = static_cast<u8>(s.present.visible_tile_flags | s.level.tables.tile_flags_table[t]);
    s.present.overlay_tiles_in_view = static_cast<u8>(s.present.overlay_tiles_in_view | s.level.tile_class_table[t]);
}

// The tile summaries read from the map (ViewState::summaries_from_map; c/render.c,
// pre2_view.variant): the cell (x, y) of the view takes part in the frame flags when it lies in
// the map and in the region.
bool wide_summary_cell(const Sim& g, unsigned x, unsigned y) {
    return x < kMapColumns && y < g.st.level.map_rows && view_candidate(g, wrap16(x * 16), wrap16(y * 16));
}

// Each cell of the view's first `rows` rows and all its columns that takes part in the
// summaries read from the map: visit(x, y, tile).
template <class Visit>
void for_each_view_cell(const Sim& g, unsigned rows, Visit visit) {
    const GameState& s = g.st;
    for (unsigned row = 0; row < rows; ++row) {
        for (unsigned col = 0; col < s.view.geo.cols; ++col) {
            const unsigned x = s.camera.camera_col + col, y = s.camera.camera_row + row;
            if (wide_summary_cell(g, x, y)) visit(x, y, s.level.map[y * kMapColumns + x]);
        }
    }
}

// Whether map cell `cell` lies in the original 20x12 ring window at the camera: the ring models
// exactly that window, so the widescreen simulation paints only those cells into it.
bool in_ring_window(const GameState& s, u16 cell) {
    return static_cast<u8>(cell_column(cell) - s.camera.camera_col) < kRingColumns &&
           static_cast<u8>(cell_row(cell) - s.camera.camera_row) < kRingRows;
}

// The map cell of the view's top-left tile (the low bytes of CameraRow and CameraCol).
u16 camera_cell(const GameState& s) {
    return make_cell(static_cast<u8>(s.camera.camera_row), static_cast<u8>(s.camera.camera_col));
}

// Original: DrawTileRow. The 20 map tiles from `first_cell` on into view row `view_row` (0, or the
// bottom row 11) of the ring.
void draw_tile_row(Sim& g, u16 first_cell, unsigned view_row) {
    PresentState& ps = g.st.present;
    ps.backdrop_cursor = static_cast<u16>(view_row * kRingRowBytes);
    const unsigned ring_row = (ps.row_ring + view_row) % kRingRows;
    for (unsigned k = 0; k < kRingColumns; ++k) {
        const u8 t = g.st.level.map[static_cast<u16>(first_cell + k)];
        or_tile_flags(g, t);
        blit_tile_cell(g, ring_row, (ps.column_ring + k) % kRingColumns, t);
        ps.backdrop_cursor = static_cast<u16>(ps.backdrop_cursor + kTileBytes);
    }
    // c/render.c DrawTileRow (variant): the row's columns beyond the ring.
    if (g.st.view.summaries_from_map()) {
        for (unsigned col = kRingColumns; col < g.st.view.geo.cols; ++col) {
            const unsigned x = cell_column(first_cell) + col, y = cell_row(first_cell);
            if (wide_summary_cell(g, x, y)) or_tile_flags(g, g.st.level.map[y * kMapColumns + x]);
        }
    }
}

// Original: DrawTileColumn. The 12 map tiles from `first_cell` down into view column `view_col` (0,
// or the right column 19) of the ring.
void draw_tile_column(Sim& g, u16 first_cell, u16 view_col) {
    PresentState& ps = g.st.present;
    // quirk: the cursor starts at the column number, not doubled into a byte offset as
    // DrawTileRow does, and steps 64 bytes per tile, not a tile row (render.c DrawTileColumn).
    ps.backdrop_cursor = view_col;
    const unsigned ring_col = (view_col + ps.column_ring) % kRingColumns;
    for (unsigned k = 0; k < kRingRows; ++k) {
        const u8 t = g.st.level.map[static_cast<u16>(first_cell + k * kMapColumns)];
        or_tile_flags(g, t);
        blit_tile_cell(g, (ps.row_ring + k) % kRingRows, ring_col, t);
        ps.backdrop_cursor = static_cast<u16>(ps.backdrop_cursor + kColumnWalkStep);
    }
}

// Original: DrawForegroundTile. One foreground tile of map cell `cell` (tile `tile`), drawn when
// its place in the page (16-bit, the fine scroll included) lies in the first 160 lines.
void draw_foreground_tile(Sim& g, u16 cell, u8 tile) {
    const GameState& s = g.st;
    const u8 view_row = static_cast<u8>(cell_row(cell) - s.camera.camera_row);
    const u8 view_col = static_cast<u8>(cell_column(cell) - s.camera.camera_col);
    const u16 offset = static_cast<u16>(view_row * kRingRowBytes + view_col * kTileBytes - kPageBytesPerLine * s.per_life.follow.fine_scroll);
    if (offset >= kForegroundPageLimit) return;
    ForegroundTile f;
    f.column = cell_column(cell);
    f.row = cell_row(cell);
    f.tile = tile;
    push_or_trap(g.st.present.frame.foreground, f, "DrawForegroundTile: more foreground tiles than Scene capacity");
}

// Whether the camera's tile moved since the last call (PrevCameraCol / PrevCameraRow). The row is
// only compared, and remembered, when the column did not change.
bool camera_tile_moved(GameState& s) {
    PresentState& ps = s.present;
    const u16 previous_col = ps.prev_camera_col;
    ps.prev_camera_col = s.camera.camera_col;
    if (previous_col != s.camera.camera_col) return true;
    const u16 previous_row = ps.prev_camera_row;
    ps.prev_camera_row = s.camera.camera_row;
    return previous_row != s.camera.camera_row;
}

}  // namespace

namespace present_detail {

// BlitTileCell / BlitTileToVram.
void blit_tile_cell(Sim& g, unsigned ring_row, unsigned ring_col, u8 tile) {
    TilePaint& p = ring_cell(g, ring_row, ring_col);
    const u8 tile_class = g.st.level.tile_class_table[tile];
    if (tile_class == 0) {
        p.minotaur_panel = false;
        p.valid = true;
        p.tile = tile;
        p.tile_class = 0;
        return;
    }
    restore_tile_backdrop(g, p);
    if (tile_class == 1) return;
    p.tile = tile;          // masked: the backdrop origin of the restore is kept
    p.tile_class = tile_class;
}

std::shared_ptr<const MapSnapshot> refresh_map_snapshot(Sim& g) {
    PresentState& ps = g.st.present;
    const LevelState& lv = g.st.level;
    const int rows = lv.map_rows;
    const MapSnapshot* old = ps.map_snapshot.get();
    const bool same_shape = old != nullptr && old->rows == rows;
    auto row_same = [&](int r) {
        return same_shape && !ps.map_row_marked[static_cast<std::size_t>(r)] &&
               std::memcmp(old->row[static_cast<std::size_t>(r)]->data(), &lv.map[static_cast<std::size_t>(r) * kMapColumns], kMapColumns) == 0;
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
                std::memcpy(row->data(), &lv.map[i * kMapColumns], kMapColumns);
                snap->row[i] = std::move(row);
            }
        }
        ps.map_snapshot = std::move(snap);
    }
    ps.map_row_marked.fill(false);
    return ps.map_snapshot;
}

}  // namespace present_detail

// Original: ScrollViewUp. The view moves up `fine_step` lines; crossing a tile row moves the camera
// up a row and paints the new top row. False (nothing moved) at the top of the map.
bool scroll_view_up(Sim& g, u8 fine_step) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    if (s.camera.camera_row == 0) return false;
    ps.scroll_anim_counter = static_cast<u8>(ps.scroll_anim_counter + 1);
    s.per_life.follow.fine_scroll = static_cast<u8>(s.per_life.follow.fine_scroll - fine_step);
    if (static_cast<i8>(s.per_life.follow.fine_scroll) < 0) {
        s.per_life.follow.fine_scroll = static_cast<u8>(s.per_life.follow.fine_scroll + 16);
        s.camera.camera_row = static_cast<u16>(s.camera.camera_row - 1);
        ps.row_ring = ring_previous(ps.row_ring, kRingRows);
        draw_tile_row(g, camera_cell(s), 0);
    }
    return true;
}

// ScrollViewDown's limit row.
u16 scroll_down_limit_row(const Sim& g) {
    const GameState& s = g.st;
    const u16 rows = s.view.geo.rows;
    // c/render.c ScrollViewDown (variant): the view's rows, never below row 0.
    if (s.view.has_region()) return static_cast<u16>(s.level.map_rows > rows ? s.level.map_rows - rows : 0);
    return static_cast<u16>(s.level.map_rows - kViewRows);   // wraps for a map under 11 rows
}

// ScrollViewRight's limit column: the level's CameraRightLimitCol while the player's column is at
// most 20 beyond it (signed), else the map's last camera column.
u16 scroll_right_limit_col(const Sim& g) {
    const GameState& s = g.st;
    // c/render.c ScrollViewRight (variant): the region's camera maximum replaces the
    // conditional header / far-right limit.
    if (s.view.has_region()) return s.view.camera_max_col;
    const int player_col = s.slots.player.x >> 4;
    const u16 limit = s.live.header.camera_right_limit_col;
    return static_cast<i16>(limit) >= player_col - 20 ? limit : kFarRightLimitCol;
}

// Original: ScrollViewDown. The view moves down `fine_step` lines; crossing a tile row moves the
// camera down a row and paints the new bottom row (at the limit row the fine scroll is dropped).
// False (nothing moved) at the limit.
bool scroll_view_down(Sim& g, u8 fine_step) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    const u16 limit = scroll_down_limit_row(g);
    if (s.camera.camera_row >= limit) return false;
    ps.scroll_anim_counter = static_cast<u8>(ps.scroll_anim_counter + 1);
    s.per_life.follow.fine_scroll = static_cast<u8>(s.per_life.follow.fine_scroll + fine_step);
    if (s.per_life.follow.fine_scroll < 16) return true;
    s.per_life.follow.fine_scroll = static_cast<u8>(s.per_life.follow.fine_scroll - 16);
    s.camera.camera_row = static_cast<u16>(s.camera.camera_row + 1);
    if (s.camera.camera_row >= limit) s.per_life.follow.fine_scroll = 0;
    ps.row_ring = ring_next(ps.row_ring, kRingRows);
    draw_tile_row(g, static_cast<u16>(camera_cell(s) + kRingBottomRow * kMapColumns), kRingBottomRow);
    return true;
}

// Original: ScrollViewLeft. The camera moves one column left and the new left column is painted.
// False (nothing moved) at the limit.
bool scroll_view_left(Sim& g) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    // c/render.c ScrollViewLeft (variant): the region's camera minimum (camera_left_limit_col:
    // 0 for the original camera).
    if (s.camera.camera_col <= camera_left_limit_col(g)) return false;
    s.camera.camera_col = static_cast<u16>(s.camera.camera_col - 1);
    ps.column_ring = ring_previous(ps.column_ring, kRingColumns);
    draw_tile_column(g, camera_cell(s), 0);
    return true;
}

// Original: ScrollViewRight. The camera moves one column right and the new right column is painted.
// False (nothing moved) at the limit.
bool scroll_view_right(Sim& g) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    if (s.camera.camera_col >= scroll_right_limit_col(g)) return false;
    s.camera.camera_col = static_cast<u16>(s.camera.camera_col + 1);
    ps.column_ring = ring_next(ps.column_ring, kRingColumns);
    draw_tile_column(g, static_cast<u16>(camera_cell(s) + kRingRightColumn), kRingRightColumn);
    // c/render.c ScrollViewRight (variant): the view's new right column joins the summaries.
    if (s.view.summaries_from_map()) {
        const unsigned x = s.camera.camera_col + s.view.geo.cols - 1u;
        for (unsigned row = 0; row < s.view.geo.summary_rows; ++row) {
            const unsigned y = s.camera.camera_row + row;
            if (wide_summary_cell(g, x, y)) or_tile_flags(g, s.level.map[y * kMapColumns + x]);
        }
    }
    return true;
}

// Original: RedrawOverlayTiles. Repaint the tiles of class 1 or more (backdrop and masked tiles) of
// the 20x12 window, after a vertical scroll, or when the camera's tile moved while the grid is
// dirty. Rebuilds the tile-flag summary and the dirty flag of the window.
void redraw_overlay_tiles(Sim& g) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    if (ps.scroll_anim_counter == 0) {
        if (!camera_tile_moved(s)) return;
        if (s.present.overlay_tiles_in_view == 0) return;
    }

    s.present.overlay_tiles_in_view = 0;
    ps.scroll_anim_counter = 0;
    ps.visible_tile_flags = 0;
    const bool wide = s.view.summaries_from_map();
    if (wide) {
        // c/render.c RedrawOverlayTiles (variant): the summaries over the whole view; the ring
        // below is repainted as presentation bookkeeping only.
        for_each_view_cell(g, s.view.geo.summary_rows, [&](unsigned, unsigned, u8 t) {
            ps.visible_tile_flags = static_cast<u8>(ps.visible_tile_flags | s.level.tables.tile_flags_table[t]);
            if (s.level.tile_class_table[t] >= 1) s.present.overlay_tiles_in_view = 1;
        });
    }
    const u8 wide_flags = ps.visible_tile_flags;
    const u8 wide_dirty = s.present.overlay_tiles_in_view;
    const u16 top_left = camera_cell(s);
    for (unsigned row = 0; row < kRingRows; ++row) {
        ps.backdrop_cursor = static_cast<u16>(row * kRingRowBytes);
        for (unsigned col = 0; col < kRingColumns; ++col) {
            const u8 t = s.level.map[static_cast<u16>(top_left + row * kMapColumns + col)];
            ps.visible_tile_flags = static_cast<u8>(ps.visible_tile_flags | s.level.tables.tile_flags_table[t]);
            if (s.level.tile_class_table[t] >= 1) {
                s.present.overlay_tiles_in_view = 1;
                blit_tile_cell(g, (ps.row_ring + row) % kRingRows, (ps.column_ring + col) % kRingColumns, t);
            }
            ps.backdrop_cursor = static_cast<u16>(ps.backdrop_cursor + kTileBytes);
        }
    }
    ps.backdrop_cursor = static_cast<u16>(kRingRows * kRingRowBytes);   // where the walk leaves it
    if (wide) {
        ps.visible_tile_flags = wide_flags;
        s.present.overlay_tiles_in_view = wide_dirty;
    }
}

// Original: AnimateTiles. While an animated tile is in view, every 4th frame (every 2nd from a wind
// of 20 on) the animation moves to its next phase (three phases) and the animated tiles of the view
// are repainted. Rebuilds the tile-flag summary and the animated-tile flag.
void animate_tiles(Sim& g) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    if (s.present.animated_tiles_in_view == 0) return;
    const unsigned frame_mask = s.per_life.world.snow_wind >= kStrongWind ? 1u : 3u;
    s.per_life.clock.anim_tick_counter = static_cast<u8>(s.per_life.clock.anim_tick_counter + 1);
    if (s.per_life.clock.anim_tick_counter & frame_mask) return;
    u8 phase = static_cast<u8>(s.session.tile_anim_phase.index + 1);
    if (phase == AnimPhaseRef::kPhaseCount) phase = 0;
    s.session.tile_anim_phase.index = phase;
    ps.visible_tile_flags = 0;
    s.present.animated_tiles_in_view = 0;
    const bool wide = s.view.summaries_from_map();
    if (wide) {
        // c/render.c AnimateTiles (variant): the summaries over the view's rows and columns; the
        // ring below is repainted as presentation bookkeeping only.
        for_each_view_cell(g, s.view.geo.rows, [&](unsigned, unsigned, u8 t) {
            ps.visible_tile_flags = static_cast<u8>(ps.visible_tile_flags | s.level.tables.tile_flags_table[t]);
            if (s.level.anim_tile_flags[t] != 0) s.present.animated_tiles_in_view = 1;
        });
    }
    const u8 wide_flags = ps.visible_tile_flags;
    const u8 wide_anim = s.present.animated_tiles_in_view;
    const u16 top_left = camera_cell(s);
    // quirk: BackdropCursor is not set here: a class >= 1 animated tile restores the backdrop
    // from whatever the last row/column/overlay draw left in it (render.c AnimateTiles). Only 11
    // of the 12 ring rows are redrawn.
    for (unsigned row = 0; row < kViewRows; ++row) {
        for (unsigned col = 0; col < kRingColumns; ++col) {
            const u8 t = s.level.map[static_cast<u16>(top_left + row * kMapColumns + col)];
            ps.visible_tile_flags = static_cast<u8>(ps.visible_tile_flags | s.level.tables.tile_flags_table[t]);
            if (s.level.anim_tile_flags[t] != 0) {
                s.present.animated_tiles_in_view = 1;
                const u8 animated = s.level.anim_phase_tables[phase][t];
                blit_tile_cell(g, (ps.row_ring + row) % kRingRows, (ps.column_ring + col) % kRingColumns, animated);
            }
        }
    }
    if (wide) {
        ps.visible_tile_flags = wide_flags;
        s.present.animated_tiles_in_view = wide_anim;
    }
}

// Start a complete scene of the current level view.
void build_world_scene(Sim& g) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    GameplayScene& gs = ps.frame;
    gs.surface = Surface::World;
    gs.sprites.clear();
    gs.dots.clear();
    gs.foreground.clear();
    gs.panel.clear();
    gs.camera_x = camera_px_x(s);
    gs.camera_y = camera_px_y(s);
    gs.fine_scroll = s.per_life.follow.fine_scroll;
    gs.shake_rows = s.per_life.shake.rows;
    gs.view_width = s.view.geo.width_px;
    gs.view_height = kViewHeight;
    gs.camera_cut = ps.view_cut;
    ps.view_cut = CameraCut::None;
    gs.level_flags = s.live.header.level_flags;
    gs.room = s.per_life.follow.scroll_follow_gate;
    gs.camera_limit_column = s.live.header.camera_right_limit_col;
    const auto& level = g.level_assets(s.level.loaded_level);
    gs.authored_camera_limit_column = level.file.header.camera_right_limit_col;
    gs.locked_arrival = gs.room && std::ranges::any_of(level.state.block.cave_triggers, [&](const auto& cave) {
        return cave.source_tile != assets::kCaveTriggerUnused && cave.gate &&
            gs.camera_x == lo8(cave.camera) * 16 && gs.camera_y == hi8(cave.camera) * 16;
    });
    gs.modern = s.view.modern_camera() ? s.view.modern.view : ModernCameraView{};
    gs.foreground_enabled = g.cfg.foreground_tiles;
    gs.map = refresh_map_snapshot(g);
    gs.anim_phase = s.session.tile_anim_phase.index;
    // A view wider than the ring is drawn from the map and the animation phase: the ring's
    // paints (edge loads not yet animated, restored backdrop origins) cover only its left 20
    // columns.
    const bool ring_window = gs.view_width == kViewWidth;
    gs.minotaur_panel = ring_window && s.level.loaded_level == kLevelMinotaur ? ps.minotaur_panel : std::nullopt;
    if (gs.minotaur_panel) {
        gs.minotaur_panel->row = (kRingRows - ps.row_ring) % kRingRows;
        gs.minotaur_panel->column = (MinotaurPanel::view_column + kRingColumns - ps.column_ring) % kRingColumns;
    }
    for (unsigned r = 0; r < kRingRows; ++r)
        for (unsigned c = 0; c < kRingColumns; ++c)
            gs.paints[r * kRingColumns + c] =
                ring_window ? ring_cell(g, (ps.row_ring + r) % kRingRows, (ps.column_ring + c) % kRingColumns) : TilePaint{};
}

// Original: RedrawTileIfVisible (player.c). A changed map cell is repainted when it lies in the
// view. True when it did.
bool redraw_tile_if_visible(Sim& g, u8 tile, u16 cell) {
    GameState& s = g.st;
    const u8 view_col = static_cast<u8>(cell_column(cell) - s.camera.camera_col);
    const u8 view_row = static_cast<u8>(cell_row(cell) - s.camera.camera_row);
    // c/player.c RedrawTileIfVisible (variant): the view's columns and summary rows.
    if (view_col >= s.view.geo.cols || view_row >= s.view.geo.summary_rows) return false;
    // With the summaries read from the map the ring paints only its own window (presentation
    // bookkeeping).
    if (!s.view.summaries_from_map() || in_ring_window(s, cell)) blit_tile_to_ring(g, tile, cell);
    s.present.animated_tiles_in_view = 1;
    return true;
}

// Original: BlitTileToRing. The ring cell of a map cell is (row mod 12, column mod 20).
void blit_tile_to_ring(Sim& g, u8 tile, u16 cell) {
    blit_tile_cell(g, cell_row(cell) % kRingRows, cell_column(cell) % kRingColumns, tile);
}

// DrawLevel9Panel (objects.c), the picture half: the minotaur's pose `pose` (bosses.md 4.5; 2 is
// the defeated picture), the map block at columns 20 + 6 * pose on, rows 0..6, copied into ring
// rows 0..6, columns 12..17. Only the ring changes: the map and the game state do not.
void record_level9_panel(Sim& g, u8 pose, bool defeated) {
    g.st.present.minotaur_panel = MinotaurPanel{pose, defeated};
    const unsigned first = MinotaurPanel::source_column + MinotaurPanel::columns * pose;
    for (unsigned r = 0; r < MinotaurPanel::rows; ++r) {
        for (unsigned c = 0; c < MinotaurPanel::columns; ++c) {
            TilePaint& p = ring_cell(g, r, MinotaurPanel::view_column + c);
            p.valid = true;
            p.tile = g.st.level.map[static_cast<u16>(first + r * kMapColumns + c)];
            p.tile_class = 0;
            p.minotaur_panel = true;
        }
    }
}

// EnterLevelView, the body between ClearStaggeredBlocks and RevealLevelColumns: the camera at the
// map's top-left, the ring painted, the camera placed by the fixed step, the entry pan, and the
// first image.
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
    ps.minotaur_panel.reset();
    for (unsigned row = 0; row < kRingRows; ++row) {
        for (unsigned col = 0; col < kRingColumns; ++col) {
            // BlitTileToVram without or_tile_flags; BackdropCursor is the stale value.
            blit_tile_cell(g, row, col, s.level.map[row * kMapColumns + col]);
        }
    }
    // The modern camera: the fixed step seeds its controller (the camera placed, no glide); the
    // entry pan is the original camera's (project's own rule: skipped).
    do {
        update_camera_fixed_step(g);
    } while (s.per_life.follow.v_scroll_active != 0 || s.per_life.follow.h_scroll_dir != FollowDir::Idle);
    if (s.live.header.level_flags.follows_horizontally() && !s.view.modern_camera()) {
        // c/level.c EnterLevelView (variant): the threshold and the pan are half the view.
        // The player's column relative to the camera is compared unsigned.
        const u16 player_view_col = static_cast<u16>((s.slots.player.x >> 4) - s.camera.camera_col);
        if (player_view_col >= s.view.geo.entry_pan_threshold) {
            for (unsigned k = 0; k < s.view.geo.entry_pan_tiles; ++k) scroll_view_right(g);
        }
    }
    s.present.overlay_tiles_in_view = 1;
    ps.request_full_redraw();
    redraw_overlay_tiles(g);
    build_world_scene(g);
}

// Original: DrawForegroundOverSprites. The foreground tiles (tile flag 40h) drawn over the sprites,
// when enabled and the view holds any.
void draw_foreground_over_sprites(Sim& g) {
    GameState& s = g.st;
    if (!g.cfg.foreground_tiles) return;               // the original's FRONT.SQZ option
    if (!(s.present.visible_tile_flags & assets::kTileFlagForeground)) return;
    const auto& map = s.level.map;
    const auto& flags = s.level.tables.tile_flags_table;
    if (s.view.summaries_from_map()) {
        // c/render.c DrawForegroundOverSprites (variant): every foreground tile of the view's
        // rows and columns, as world cells (the wide renderer draws them over the sprites).
        for_each_view_cell(g, s.view.geo.rows, [&](unsigned x, unsigned y, u8 t) {
            if (!(flags[t] & assets::kTileFlagForeground)) return;
            ForegroundTile f;
            f.column = static_cast<u8>(x);
            f.row = static_cast<u8>(y);
            f.tile = t;
            push_or_trap(g.st.present.frame.foreground, f, "DrawForegroundOverSprites: more foreground tiles than Scene capacity");
        });
        return;
    }
    // Around each sprite the last pass drew: the columns from two left of its anchor tile to one
    // right, in three rows from the tile above the anchor upwards (four, starting one row lower,
    // when the anchor is not on a tile boundary). The original's tests per column offset: the
    // left two have no right bound.
    auto column_tested = [](int view_col, int offset) {
        const int column = view_col + offset;
        return column >= 0 && (offset < 0 || column < static_cast<int>(kRingColumns));
    };
    for (unsigned slot = 0; slot < kSlotCount; ++slot) {
        const SlotHeader& h = s.slots.header(slot);
        if (h.is_free() || !h.drawn()) continue;
        // The cell above the anchor: the row (anchor row - 1, 16-bit) is moved into place by
        // swapping its bytes. quirk: a negative row (an anchor in the top tile row or above the
        // map) carries its sign byte into the column: in the top tile row the cell becomes the
        // anchor's left neighbour in row 0.
        const u16 row_above = static_cast<u16>((h.y >> 4) - 1);
        u16 cell = static_cast<u16>((h.x >> 4) + static_cast<u16>(row_above << 8 | row_above >> 8));
        u8 view_row = static_cast<u8>(cell_row(cell) - s.camera.camera_row);
        const int view_col = static_cast<i8>(cell_column(cell) - s.camera.camera_col);
        unsigned rows = 3;
        if (h.y & 0x0F) {
            cell = static_cast<u16>(cell + kMapColumns);
            ++view_row;
            ++rows;
        }
        for (; rows != 0; --rows, cell = static_cast<u16>(cell - kMapColumns)) {
            // quirk: the row count only steps while the row is in the 11 visible rows, so once a
            // row lies below them (or above the top) every row above it is skipped too.
            if (view_row >= kViewRows) continue;
            --view_row;
            for (int offset = -2; offset <= 1; ++offset) {
                if (!column_tested(view_col, offset)) continue;
                const u16 c = static_cast<u16>(cell + offset);
                if (flags[map[c]] & assets::kTileFlagForeground) draw_foreground_tile(g, c, map[c]);
            }
        }
    }
}

void note_map_cell_changed(Sim& g, u16 cell) { g.st.present.map_row_marked[cell_row(cell)] = true; }

}  // namespace pre2
