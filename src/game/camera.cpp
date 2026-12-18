// The camera (camera.md 3; recon c/level.c UpdateCameraScroll, UpdateVerticalCamera,
// UpdateHorizontalCamera, UpdateCameraShake): the original follow camera, the modern camera that
// can replace it on either axis, and the screen shake.
//
// The original camera follows the player in tiles horizontally (one column per frame while a
// direction is active) and in pixels vertically, with a dead zone on each axis: it starts moving
// when the player leaves the middle of the view and stops when he is back at a target row or
// column. Vertically a camera band (the level's CameraBandTopRow) keeps the camera from sinking
// below the band while the player is inside it.
#include <algorithm>

#include "core/trap.hpp"
#include "game/follow_camera.hpp"
#include "game/level.hpp"
#include "game/level_internal.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/tables/camera.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {
namespace {

// LevelFlags bits read by the camera.
constexpr u8 kLevelFlagAltDeadZone = 1;           // the standing player's vertical dead zone variant
constexpr u8 kLevelFlagNoHorizontalFollow = 2;    // levels 5 and 9
constexpr u8 kLevelFlagForcedDownScroll = 4;      // levels 5 and 9: the view sinks a pixel a frame

// HScrollDir.
constexpr u8 kFollowIdle = 0;
constexpr u8 kFollowRight = 1;   // any other nonzero value follows left (the original writes 2)
constexpr u8 kFollowLeft = 2;

constexpr u8 kRowStep = 16;      // a whole tile row: the fixed step of the level entry

// The camera band holds the player while his Y is at most 11 rows below the band's top row
// (compared unsigned).
u16 band_floor_y(u16 band_top_row) { return static_cast<u16>((band_top_row + 11) << 4); }

// The vertical step table (Original: VScrollStepTable / VScrollCoarseStepTable, picked through
// VScrollDirtyStepPtr): a pixel distance to the target row gives the step of this frame's
// scroll. The fine table is used while no overlay tile is in view; the coarse one (bigger steps,
// fewer overlay redraws) with overlay tiles on a slow CPU, or in the attract demos before the
// first game (camera.md 3.5).
//
// The original indexes the table with the 16-bit distance and no bound, so this models the
// bytes around the table in the original's data segment. The table starts at offset 78C6h
// there; VScrollDirtyStepPtr holds that offset plus the start index of the table it names.
// quirk: an index past the 132-byte table reads on through the constant bytes after it: from
// the fine table into the coarse one, from the coarse one into the jump arc table and the
// weapon records (camera.md 3.5, R7, tables::kVScrollStepReadWindow); further on it would read
// game state: not modelled. Reached when the player is far from the target row: a down
// distance up to 143 px when falling fast past row 11, an unbounded up distance while the
// player is far above the view.
// quirk: a negative distance wraps the 16-bit offset to the bytes before the table. Reached on
// the "up" path when the band pulls the camera up while the player is below the target row
// (e.g. -5). Counted back from the table: the two bytes of VScrollDirtyStepPtr itself, the zero
// word that ends the frame hot-spot tables, then those 460 (hot_x, hot_y) byte pairs from the
// last frame down (hot_y as the sprite loader rewrote it).
constexpr u16 kVScrollStepTableOffset = 0x78C6;

u8 vertical_scroll_step(const Sim& g, u16 distance) {
    const u16 table_start =
        g.st.camera.grid_dirty_flag == 0 ? VScrollStepRef::kFine : g.st.session.vscroll_dirty_step_ptr.index;
    const u16 index = static_cast<u16>(table_start + distance);
    if (index < tables::kVScrollStepReadWindow.size()) return tables::kVScrollStepReadWindow[index];
    const unsigned bytes_before = 0x10000u - index;   // 1 = the byte just before the table
    constexpr unsigned kPointerBytes = 2, kTerminatorBytes = 2;
    const unsigned hot_bytes = 2 * static_cast<unsigned>(tables::kFrameMetrics.size());
    if (bytes_before <= kPointerBytes) {
        // VScrollDirtyStepPtr, little-endian: its low byte comes first.
        const u16 pointer = static_cast<u16>(kVScrollStepTableOffset + g.st.session.vscroll_dirty_step_ptr.index);
        return bytes_before == 2 ? lo8(pointer) : hi8(pointer);
    }
    if (bytes_before <= kPointerBytes + kTerminatorBytes) return 0;
    if (bytes_before <= kPointerBytes + kTerminatorBytes + hot_bytes) {
        const unsigned offset = hot_bytes - (bytes_before - kPointerBytes - kTerminatorBytes);
        const tables::FrameMetrics& m = tables::kFrameMetrics[offset / 2];
        return (offset & 1) != 0 ? m.hot_y : m.hot_x;
    }
    unreachable_quirk("UpdateVerticalCamera: step index past the constant read window");
}

// The vertical dead zone: the player's row in the view at or beyond `low_edge` (or `high_edge`)
// starts a scroll that brings him to `low_target` (or `high_target`). Rows count from the top.
struct DeadZone {
    int low_edge, low_target;     // the player low in the view: the camera moves down
    int high_edge, high_target;   // the player high in the view: the camera moves up
};
constexpr DeadZone kDeadZoneMoving{9, 3, 2, 8};      // falling: look ahead down; rising: up
constexpr DeadZone kDeadZoneStanding{10, 9, 3, 8};
constexpr DeadZone kDeadZoneStandingAlt{8, 7, 5, 6};

// The original vertical camera (Original: UpdateVerticalCamera). `fixed_step` moves a whole row
// per frame (the level entry) instead of the table's step.
void update_vertical_camera(Sim& g, bool fixed_step) {
    GameState& s = g.st;
    PerLifeBlock& pl = s.per_life;
    const PlayerSlot& player = s.slots.player;
    const u8 flags = s.live.header.level_flags;
    if (!fixed_step && (flags & kLevelFlagForcedDownScroll) != 0) {
        (void)scroll_view_down(g, 1);
        return;
    }
    if (player.vel_y == 0) pl.v_scroll_active = 0;

    // The player's row in the view: a dead-zone edge retargets the follow.
    const i16 row_in_view = static_cast<i16>((static_cast<i16>(player.y) >> 4) - s.camera.camera_row);
    const DeadZone& zone = player.vel_y != 0                          ? kDeadZoneMoving
                           : (flags & kLevelFlagAltDeadZone) == 0 ? kDeadZoneStanding
                                                                  : kDeadZoneStandingAlt;
    int target = -1;
    if (row_in_view >= zone.low_edge) target = zone.low_target;
    else if (row_in_view <= zone.high_edge) target = zone.high_target;
    if (target >= 0) {
        pl.v_scroll_target_row = static_cast<u16>(target);
        ++pl.v_scroll_active;   // quirk: a byte counter of trigger frames, wraps to 0 (idle)
    }
    if (pl.v_scroll_active == 0) return;

    const u16 band_top = s.live.header.camera_band_top_row;
    const bool in_band = player.y <= band_floor_y(band_top);
    const i16 target_row = pl.v_scroll_target_row;
    // The pixel line the player should end on, and the player's Y in the scrolled view (both
    // 16-bit: their difference indexes the step table).
    const u16 target_y = static_cast<u16>((s.camera.camera_row + pl.v_scroll_target_row) << 4);
    const u16 player_y = static_cast<u16>(player.y - pl.fine_scroll);

    // The band pulls the camera up to its top row + 1 while the player is inside it.
    bool up = in_band && static_cast<i16>(band_top) < static_cast<i16>(s.camera.camera_row - 1);
    if (!up) {
        if (target_row == row_in_view) {
            pl.v_scroll_active = 0;
            return;
        }
        up = target_row > row_in_view;
    }
    if (up) {
        const u8 step = fixed_step ? kRowStep : vertical_scroll_step(g, static_cast<u16>(target_y - player_y));
        if (scroll_view_up(g, step)) pl.v_scroll_active = 0;
        return;
    }
    // Down, but not below the band's top row while the player is inside the band.
    if (in_band && s.camera.camera_row > band_top) {
        pl.v_scroll_active = 0;
        return;
    }
    const u8 step = fixed_step ? kRowStep : vertical_scroll_step(g, static_cast<u16>(player_y - target_y));
    if (scroll_view_down(g, step)) pl.v_scroll_active = 0;
}

// The original horizontal camera (Original: UpdateHorizontalCamera): a direction starts when the
// player nears an edge of the view (or while a push moves him), then the view scrolls a column
// per frame until he is back near the middle or the view meets its limit. The thresholds of the
// 20-column view: centre 10, start at <= 4 / >= 16, stop at <= 5 / >= 15 (camera.md 3.1). The
// widescreen simulation measures them on the original window centred in the wider view
// (ViewGeometry; c/level.c pre2_view).
void update_horizontal_camera(Sim& g) {
    GameState& s = g.st;
    const ViewGeometry& v = s.view.geo;
    const PlayerSlot& player = s.slots.player;
    const i16 column = static_cast<i16>((static_cast<i16>(player.x) >> 4) - s.camera.camera_col);
    // Compared unsigned: a player left of the view counts as outside it too.
    const bool outside_view = static_cast<u16>(column) >= v.cols;
    if (!outside_view && s.per_life.player_on_platform == 0 && player.vel_x == 0) {
        s.per_life.h_scroll_dir = kFollowIdle;
        return;
    }
    const u8 dir = s.per_life.h_scroll_dir;
    if (dir == kFollowIdle) {
        // Choose a side (by the push, else by the half of the view he is in); no scroll yet.
        const bool right = player.vel_x == 0 ? column >= v.follow_center : static_cast<i16>(player.vel_x) >= 0;
        if (right && column >= v.follow_start_right) s.per_life.h_scroll_dir = kFollowRight;
        if (!right && column <= v.follow_start_left) s.per_life.h_scroll_dir = kFollowLeft;
        return;
    }
    if (dir == kFollowRight) {
        if (column <= v.follow_stop_left || scroll_view_right(g)) s.per_life.h_scroll_dir = kFollowIdle;
        return;
    }
    if (column >= v.follow_stop_right || scroll_view_left(g)) s.per_life.h_scroll_dir = kFollowIdle;
}

// ---- the modern camera (view.hpp ModernCamera; project's own rule) ----------------------------

// How far a frame may pull the modern camera up towards the camera band's floor when it lies below
// it (the band's limit came into force under the camera): a glide, as the original's own pull-up
// is a scroll, not a jump.
constexpr int kBandPull = follow::kCatchUpMax;

// The lowest camera row the original camera rests at while the player stands where he is
// (UpdateVerticalCamera, camera.md 3.3 / 3.4): while PlayerY <= (CameraBandTopRow + 11) * 16
// (unsigned) the follow pulls the camera up until CameraRow <= CameraBandTopRow + 1 and refuses a
// down-scroll once CameraRow > CameraBandTopRow, so the camera rests at CameraBandTopRow + 1 at
// the lowest; else ScrollViewDown's limit. LevelFlags bit 2 (the forced down-scroll of levels 5
// and 9) skips the band test. It holds the modern camera's floor in levels 5, 8 and 0Dh.
u16 camera_band_row(const GameState& s, u16 limit_row) {
    if ((s.live.header.level_flags & kLevelFlagForcedDownScroll) != 0) return limit_row;
    const u16 band = s.live.header.camera_band_top_row;
    if (s.slots.player.y > band_floor_y(band)) return limit_row;
    const u32 row = u32{band} + 1u;
    return row < limit_row ? static_cast<u16>(row) : limit_row;
}

// The controller's facts of this frame: the player after this frame's update (so a dragged camera
// moves by exactly his displacement), the camera now, and the bounds the scroll primitives and the
// camera band set.
follow::FollowView modern_view(const Sim& g, bool cut) {
    const GameState& s = g.st;
    const PlayerSlot& p = s.slots.player;
    follow::FollowView v;
    v.view_w = s.view.geo.width_px;
    v.view_h = s.view.geo.height_px;
    // At a cut the player's record is placed but may not show a frame yet (EnterLevelView runs
    // before the first sprite pass): the seed frames his position all the same.
    v.subject = !p.is_free() || cut;
    v.x = static_cast<i16>(p.x);
    v.y = static_cast<i16>(p.y);
    // AirborneFlag after UpdatePlayerCollision: 2 = FinishPlayerLanding ran this frame (a landing
    // on a ground tile, or the platform branch with PlayerOnPlatform, which TryLandOnTerrainEntity
    // sets for any ride, vertical ones included); 1 = in the air; 0 = the hard-landing bounce;
    // FFh = above the map.
    v.grounded = s.per_life.airborne_flag == 2;
    v.flying = s.per_life.player_alt_mode_flag != 0;
    // Not under control: a nested Bounce / Exit / GameOver sequence, or RespawnState, EndSignal or
    // LevelEndMode set (the frame that requested them).
    const NestedKind nested = s.flow.nested;
    v.held = nested == NestedKind::Bounce || nested == NestedKind::Exit || nested == NestedKind::GameOver ||
             s.per_life.respawn_state != 0 || s.per_life.end_signal != 0 || s.per_life.level_end_mode != 0;
    v.look = s.view.modern.look;
    v.cam_x = s.camera.camera_col * 16 + s.view.modern.fine_x;
    v.cam_y = s.camera.camera_row * 16 + s.per_life.fine_scroll;
    v.min_x = camera_left_limit_col(g) * 16;
    v.max_x = scroll_right_limit_col(g) * 16;
    v.min_y = 0;
    const u16 limit_row = scroll_down_limit_row(g);
    v.max_y = camera_band_row(s, limit_row) * 16;
    if (!cut && v.cam_y > v.max_y) v.max_y = std::max(v.max_y, v.cam_y - kBandPull);
    v.cut = cut;
    v.lock_x = (s.live.header.level_flags & kLevelFlagNoHorizontalFollow) != 0;
    v.lock_y = (s.live.header.level_flags & kLevelFlagForcedDownScroll) != 0;
    return v;
}

// The camera's X to `target` through ScrollViewRight / ScrollViewLeft, one column at a time (each
// loads its edge column and applies its limit); the rest is the fine X. At a limit (and at the
// right one always) the fine X is 0.
void move_camera_x(Sim& g, int target) {
    GameState& s = g.st;
    u8& fine = s.view.modern.fine_x;
    while (target >= (s.camera.camera_col + 1) * 16) {
        if (scroll_view_right(g)) {
            fine = 0;
            return;
        }
    }
    while (target < s.camera.camera_col * 16) {
        if (scroll_view_left(g)) {
            fine = 0;
            return;
        }
    }
    fine = static_cast<u8>(target - s.camera.camera_col * 16);
    if (s.camera.camera_col >= scroll_right_limit_col(g)) fine = 0;
}

// The camera's Y to `target` through ScrollViewDown / ScrollViewUp in pixel steps that end on a
// tile row (each crossing loads its edge row and applies the limit). ScrollViewUp does nothing at
// CameraRow 0, where a FineScroll above 0 is taken off directly (no row changes).
void move_camera_y(Sim& g, int target) {
    GameState& s = g.st;
    u8& fine = s.per_life.fine_scroll;
    for (;;) {
        const int y = s.camera.camera_row * 16 + fine;
        if (y < target) {
            const int step = std::min(target - y, std::max(1, 16 - fine));
            if (scroll_view_down(g, static_cast<u8>(step))) return;
        } else if (y > target) {
            if (s.camera.camera_row == 0) {
                fine = static_cast<u8>(std::max(target, 0));
                return;
            }
            const int step = std::min(y - target, fine == 0 ? 16 : static_cast<int>(fine));
            if (scroll_view_up(g, static_cast<u8>(step))) return;
        } else {
            return;
        }
    }
}

// One step of the modern camera on its axes (`cut`: seeded). The original's scroll state of those
// axes stays 0.
void update_modern_camera(Sim& g, bool cut) {
    GameState& s = g.st;
    ModernCamera& m = s.view.modern;
    const follow::FollowView v = modern_view(g, cut);
    const follow::FollowStep r = follow::follow_step(m.state, v);
    m.state = r.state;
    m.look = 0;
    if (!v.lock_x) {
        s.per_life.h_scroll_dir = 0;
        move_camera_x(g, r.x);
    }
    if (!v.lock_y) {
        s.per_life.v_scroll_active = 0;
        move_camera_y(g, r.y);
    }
    // The overlay's record, in the picture of the camera reached.
    const int ox = r.x - (v.lock_x ? v.cam_x : s.camera.camera_col * 16 + m.fine_x);
    const int oy = r.y - (v.lock_y ? v.cam_y : s.camera.camera_row * 16 + s.per_life.fine_scroll);
    ModernCameraView& d = m.view;
    d.active = true;
    d.held = v.held;
    d.zone_left = static_cast<i16>(r.zone_left + ox);
    d.zone_right = static_cast<i16>(r.zone_right + ox);
    d.band_top = static_cast<i16>(r.band_top + oy);
    d.band_bottom = static_cast<i16>(r.band_bottom + oy);
    d.lead = static_cast<i16>(r.state.lead);
    d.look = static_cast<i16>(r.state.look);
    d.anchor_x = static_cast<i16>(v.x);
    d.anchor_y = static_cast<i16>(v.y - follow::kBodyAbove);
}

// While a follow gate holds the camera (a locked room, a boss arena) the controller keeps its
// state but forgets the player's last position: when the gate opens, the gap is closed by a
// glide, not by one frame's drag.
void hold_modern_camera(Sim& g) {
    ModernCamera& m = g.st.view.modern;
    m.look = 0;
    m.state.has_subject = false;
    m.state.catch_x = m.state.catch_y = 0;
    m.state.look = 0;
}

// One frame of the camera (Original: UpdateCameraScroll): nothing while a follow gate holds it
// (ScrollFollowGate: cave rooms, boss arenas).
void update_camera_scroll(Sim& g, bool fixed_step) {
    if (g.st.per_life.scroll_follow_gate != 0) {
        if (g.st.view.modern.active) hold_modern_camera(g);
        return;
    }
    if (g.st.view.modern.active) {
        update_modern_camera(g, fixed_step);
        if ((g.st.live.header.level_flags & kLevelFlagForcedDownScroll) != 0) update_vertical_camera(g, fixed_step);
        return;
    }
    if ((g.st.live.header.level_flags & kLevelFlagNoHorizontalFollow) == 0) update_horizontal_camera(g);
    update_vertical_camera(g, fixed_step);
}

}  // namespace

void seed_modern_camera(Sim& g) {
    if (g.st.view.modern.active) update_modern_camera(g, true);
}

// The level entry's camera, a whole row per step (Original: UpdateCameraFixedStep).
void update_camera_fixed_step(Sim& g) { update_camera_scroll(g, true); }

// The camera of a frame of play (Original: UpdateCameraFollow).
void update_camera_follow(Sim& g) { update_camera_scroll(g, false); }

// The screen shake (Original: UpdateCameraShake): while ShakeMagnitude is 2 or more, every other
// frame shifts the picture down by the magnitude, jolts the player 3 px up (gameplay: gravity and
// collision see it next frame) and grows the magnitude by one; the player's update takes one off
// every frame, so the shake dies down one per two frames (effects.md 2).
void update_camera_shake(Sim& g) {
    GameState& s = g.st;
    PerLifeBlock& pl = s.per_life;
    if (pl.shake_magnitude == 0) return;
    if (pl.shake_magnitude == 1) {
        pl.shake_rows = 0;
        return;
    }
    // Crouching (state 5) and crawling at full speed (the crawl's animation key is the low byte
    // of its speed, 20h: player.md 3) keep the player on the ground.
    constexpr u8 kAnimCrouch = 5;
    constexpr u8 kAnimCrawlFullSpeed = 0x20;
    u16 rows = 0;
    if ((pl.sprite_pass_counter & 1) != 0) {
        PlayerSlot& player = s.slots.player;
        if (player.current_anim_id != kAnimCrouch && player.current_anim_id != kAnimCrawlFullSpeed)
            player.y = static_cast<u16>(player.y - 3);
        ++pl.shake_magnitude;   // a byte: wraps to 0 (no shake) after 255
        rows = pl.shake_magnitude;
    }
    pl.shake_rows = rows;
}

}  // namespace pre2
