// Presentation state for the next scene, camera cuts and the closing iris.
#pragma once

#include <array>
#include <memory>

#include "core/int.hpp"
#include "game/records.hpp"
#include "game/scene.hpp"

namespace pre2 {

inline constexpr std::size_t kRingColumns = kPaintColumns;   // 20
inline constexpr std::size_t kRingRows = kPaintRows;         // 12

struct PresentState {
    // ---- original variables -------------------------------------------------------------------
    // RingTileOffset is not kept: every writer computes it from the current ColumnRing / RowRing
    // (ComputeRingTileOffset: the ring start + 2 * ColumnRing + 640 * RowRing), so a ring position is
    // always (RowRing + r) mod 12, (ColumnRing + c) mod 20.
    u16 column_ring = 0;             // ColumnRing: ring column of view column 0, 0..19
    u16 row_ring = 0;                // RowRing: ring row of view row 0, 0..11
    u16 backdrop_cursor = 0;         // BackdropCursor, relative to the backdrop
    u32 hud_cache_score = 0;         // HudCacheScoreLow/High..HudCacheBonus: last drawn values
    u8 hud_cache_lives = 0;
    u8 hud_cache_hearts = 0;
    u8 hud_cache_bonus = 0;

    // ---- bookkeeping for the Scene ------------------------------------------------------------
    // The tile ring as painted, indexed [ring_row * 20 + ring_col] like the original's VRAM ring.
    std::array<TilePaint, kRingColumns * kRingRows> ring{};
    std::optional<MinotaurPanel> minotaur_panel;
    GameplayScene frame;
    Transition iris;
    StaticList<IrisPass, kMaxIrisPasses> iris_history;
    // Keep interpolation cut across the first two views after a discontinuity.
    CameraCut view_cut = CameraCut::None;
    CameraCut following_view_cut = CameraCut::None;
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
};

}  // namespace pre2
