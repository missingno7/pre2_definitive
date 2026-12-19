// PresentState: presentation bookkeeping kept by the simulation side: the displayed
// tile grid model (tile ring, ring rows/columns, the camera the ring was drawn for, redraw
// counters), HUD displayed values, display/draw page roles, the composing and
// shown Scene image records and the render-slot generations (game/scene.hpp recording contract).
//
// Two kinds of fields:
//   * original variables (STATE_MAP.md rows "owned by PresentState"): later game behaviour
//     depends on them (the overlay redraw and the HUD redraw decisions, the backdrop origin of a
//     restored cell, the ring position of an edge load). They keep the original's widths.
//   * bookkeeping that only shapes the Scene: the ring paint grid, the two image records, the
//     pending camera cuts, the slot generations, the counters of the Scene header and the
//     newest map snapshot. Gameplay never reads them.
#pragma once

#include <array>
#include <memory>

#include "core/int.hpp"
#include "game/records.hpp"
#include "game/scene.hpp"

namespace pre2 {

// One of the two video pages as the Scene describes it: the picture composed into it and the
// transition edits applied to it since (game/scene.hpp "The two images").
struct PresentImage {
    GameplayScene game;
    Transition transition;
};

inline constexpr std::size_t kRingColumns = kPaintColumns;   // 20
inline constexpr std::size_t kRingRows = kPaintRows;         // 12

// PrevCameraCol values that match no camera column, so that the next tile pass redraws the whole
// view and the overlay. LoadLevel writes the second, everything else the first; the trace observes
// the word, so both are kept.
inline constexpr u16 kRedrawRequest = 0x55AA;
inline constexpr u16 kRedrawRequestAtLoad = 0xAA55;

struct PresentState {
    // ---- original variables -------------------------------------------------------------------
    // RingTileOffset is not kept: every writer computes it from the current ColumnRing / RowRing
    // (ComputeRingTileOffset: the ring start + 2 * ColumnRing + 640 * RowRing), so a ring position is
    // always (RowRing + r) mod 12, (ColumnRing + c) mod 20.
    u16 column_ring = 0;             // ColumnRing: ring column of view column 0, 0..19
    u16 row_ring = 0;                // RowRing: ring row of view row 0, 0..11
    u16 prev_camera_col = 0;         // PrevCameraCol, or kRedrawRequest / kRedrawRequestAtLoad
    u16 prev_camera_row = 0;         // PrevCameraRow
    u8 visible_tile_flags = 0;       // VisibleTileFlags: OR of TileFlagsTable over the view
    // GridDirtyFlag: OR of TileClassTable over the view (nonzero: a tile of class 1 or more, drawn
    // over the backdrop, is in view; the camera then takes the coarse vertical steps, and a moved
    // camera tile redraws the overlay).
    u8 overlay_tiles_in_view = 0;
    u8 animated_tiles_in_view = 0;   // AnimVisibleFlag: OR of AnimTileFlags over the view (AnimateTiles runs)
    u8 scroll_anim_counter = 0;      // ScrollAnimCounter: vertical scroll steps since the last redraw
    u16 backdrop_cursor = 0;         // BackdropCursor, relative to the backdrop
    u16 hud_cache_score_low = 0;     // HudCacheScoreLow..HudCacheBonus: last drawn values
    u16 hud_cache_score_high = 0;
    u8 hud_cache_lives = 0;
    u8 hud_cache_energy = 0;
    u8 hud_cache_bonus = 0;

    // ---- bookkeeping for the Scene ------------------------------------------------------------
    // The tile ring as painted, indexed [ring_row * 20 + ring_col] like the original's VRAM ring.
    std::array<TilePaint, kRingColumns * kRingRows> ring{};
    // The two pages. composing = the DrawPage record; the other one is on screen (DisplayPage).
    // SetLevelVideoMode makes image 1 (page 0x2000) the composing one.
    std::array<PresentImage, 2> images{};
    u8 composing = 1;
    // The camera cut each image carries into its next World image (CopyRingWindowToPage).
    std::array<CameraCut, 2> pending_cut{{CameraCut::None, CameraCut::None}};
    // Render-slot generations (scene.hpp "Identity of sprites"), the widescreen simulation's
    // extension slots 116.. included.
    std::array<u32, kWideSlotCount> slot_generation{};
    // Slot 0 (the player's overlay) was occupied at the last sprite pass (scene.hpp rule (e)).
    bool overlay_seen = false;
    u32 level_epoch = 0;            // LoadLevel count (Scene::level_epoch)
    u32 sim_frame = 0;               // MainFrameLoop iterations (Scene::sim_frame)
    u32 sim_step = 0;                // DrawSpriteObjects calls (Scene::sim_step)
    // The newest map snapshot and the rows a writer announced (note_map_cell_changed); the
    // snapshot is refreshed by comparing the live map at CopyRingWindowToPage.
    std::shared_ptr<const MapSnapshot> map_snapshot;
    std::array<bool, 256> map_row_marked{};

    // The whole view and the overlay are redrawn by the next tile pass.
    void request_full_redraw() { prev_camera_col = kRedrawRequest; }
};

}  // namespace pre2
