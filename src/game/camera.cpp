// Camera: UpdateCameraFixedStep (MODULE3 cs:5634), UpdateCameraFollow (cs:5643),
// UpdateCameraScroll (cs:5649), UpdateVerticalCamera (cs:5663), UpdateHorizontalCamera
// (cs:57A8) and UpdateCameraShake (cs:4C30) of c/level.c. camera.md 3, game-state.md 4.2.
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

// The value VScrollDirtyStepPtr holds in the original: the DATA offset of the step table it
// names (VScrollStepTable ds:78C6; the coarse table follows it).
constexpr u16 kVScrollStepTableOffset = 0x78C6;

// The step table byte at `base` + bx (bx the unbounded unsigned pixel distance; the original
// reads DS:(table + bx) with a 16-bit offset).
// quirk: an index past the 132-byte table reads on through the constant bytes after it
// (camera.md 3.5, R7, tables::kVScrollStepReadWindow); further on it would read game state: not
// modelled.
// quirk: a negative distance (the band pull-up of the "up" path with the player below the target
// row, e.g. -5) wraps the offset to the bytes before VScrollStepTable. Counted back from the
// table: the two bytes of VScrollDirtyStepPtr, the zero word that ends FrameHotX / FrameHotY,
// then those 460 byte pairs from the last frame down (hot_y as LoadSpriteSheet rewrote it).
u8 vscroll_step(const Sim& g, u16 bx) {
    const u16 base = g.st.camera.grid_dirty_flag == 0 ? VScrollStepRef::kFine : g.st.session.vscroll_dirty_step_ptr.index;
    const u16 i = w16(base + bx);
    if (i < tables::kVScrollStepReadWindow.size()) return tables::kVScrollStepReadWindow[i];
    const unsigned back = 0x10000u - i;   // 1 = the byte just before the table
    constexpr unsigned kPointerBytes = 2, kTerminatorBytes = 2;
    const unsigned hot_bytes = 2 * static_cast<unsigned>(tables::kFrameMetrics.size());
    if (back <= kPointerBytes) {
        const u16 ptr = w16(kVScrollStepTableOffset + g.st.session.vscroll_dirty_step_ptr.index);
        return back == 2 ? lo8(ptr) : hi8(ptr);
    }
    if (back <= kPointerBytes + kTerminatorBytes) return 0;
    if (back <= kPointerBytes + kTerminatorBytes + hot_bytes) {
        const unsigned off = hot_bytes - (back - kPointerBytes - kTerminatorBytes);
        const tables::FrameMetrics& m = tables::kFrameMetrics[off / 2];
        return (off & 1) != 0 ? m.hot_y : m.hot_x;
    }
    unreachable_quirk("UpdateVerticalCamera: step index past the constant read window");
}

// UpdateVerticalCamera (MODULE3 cs:5663). `fixed_step` is CameraFixedStep.
void update_vertical_camera(Sim& g, bool fixed_step) {
    GameState& s = g.st;
    PerLifeBlock& pl = s.per_life;
    const u8 flags = s.live.header.level_flags;
    if (!fixed_step && (flags & 4) != 0) {
        (void)scroll_view_down(g, 1);
        return;
    }
    if (s.slots.player.vel_y == 0) pl.v_scroll_active = 0;
    const u16 dx = w16(sar16(s.slots.player.y, 4) - s.camera.camera_row);
    bool set = false;
    u16 ax = 0;
    if (s.slots.player.vel_y != 0) {
        ax = 3;
        if (s16(dx) >= 9) {
            set = true;
        } else {
            ax = 8;
            set = s16(dx) <= 2;
        }
    } else if ((flags & 1) == 0) {
        ax = 9;
        if (s16(dx) >= 0x0A) {
            set = true;
        } else {
            ax = 8;
            set = s16(dx) <= 3;
        }
    } else {
        ax = 7;
        if (s16(dx) >= 8) {
            set = true;
        } else {
            ax = 6;
            set = s16(dx) <= 5;
        }
    }
    if (set) {
        pl.v_scroll_target_row = ax;
        pl.v_scroll_active = b8(pl.v_scroll_active + 1);   // quirk: byte counter, wraps
    }
    if (pl.v_scroll_active == 0) return;
    const u16 band_top = s.live.header.camera_band_top_row;
    bool up = false;
    const u16 lph = w16((band_top + 0x0B) << 4);
    if (s.slots.player.y <= lph) up = s16(band_top) < s16(w16(s.camera.camera_row - 1));
    if (!up) {
        if (pl.v_scroll_active == 0) return;
        const i16 w = s16(pl.v_scroll_target_row);
        if (w == s16(dx)) {
            pl.v_scroll_active = 0;
            return;
        }
        if (w > s16(dx)) {
            up = true;
        } else {
            const u16 lim = w16((band_top + 0x0B) << 4);
            if (!(s.slots.player.y > lim) && s.camera.camera_row > band_top) {
                pl.v_scroll_active = 0;
                return;
            }
            u8 step = 0x10;
            if (!fixed_step) {
                const u16 y = w16(s.slots.player.y - pl.fine_scroll);
                const u16 row = w16((s.camera.camera_row + pl.v_scroll_target_row) << 4);
                step = vscroll_step(g, w16(y - row));
            }
            if (scroll_view_down(g, step)) pl.v_scroll_active = 0;
            return;
        }
    }
    // loc_576A: the player is above the dead zone.
    u8 step = 0x10;
    if (!fixed_step) {
        const u16 y = w16(s.slots.player.y - pl.fine_scroll);
        step = vscroll_step(g, w16(w16((s.camera.camera_row + pl.v_scroll_target_row) << 4) - y));
    }
    if (scroll_view_up(g, step)) pl.v_scroll_active = 0;
}

// UpdateHorizontalCamera (MODULE3 cs:57A8). Thresholds of the 20-column view: band 20, centre
// 10, start <= 4 / >= 16, stop <= 5 / >= 15 (camera.md 3.1). The widescreen simulation reads
// them from the view geometry (c/level.c UpdateHorizontalCamera, pre2_view.cols and follow_*:
// the original window centred in the wider view); classic they are the constants above.
void update_horizontal_camera(Sim& g) {
    GameState& s = g.st;
    const ViewGeometry& v = s.view.geo;
    const u16 dx = w16(sar16(s.slots.player.x, 4) - s.camera.camera_col);
    const i16 sdx = s16(dx);
    if (!(dx >= v.cols || s.per_life.player_on_platform != 0 || s.slots.player.vel_x != 0)) {
        s.per_life.h_scroll_dir = 0;
        return;
    }
    const u8 dir = s.per_life.h_scroll_dir;
    if (dir == 0) {   // loc_57F6: start a direction (no scroll this frame)
        bool right;
        if (s.slots.player.vel_x == 0) right = sdx >= s16(v.follow_center);
        else right = (s.slots.player.vel_x_high() & 0x80) == 0;
        if (!right) {
            if (sdx <= s16(v.follow_start_left)) s.per_life.h_scroll_dir = 2;
        } else {
            if (sdx >= s16(v.follow_start_right)) s.per_life.h_scroll_dir = 1;
        }
        return;
    }
    if (dir == 1) {
        if (sdx <= s16(v.follow_stop_left)) {
            s.per_life.h_scroll_dir = 0;
            return;
        }
        if (scroll_view_right(g)) s.per_life.h_scroll_dir = 0;
        return;
    }
    if (sdx >= s16(v.follow_stop_right)) {
        s.per_life.h_scroll_dir = 0;
        return;
    }
    if (scroll_view_left(g)) s.per_life.h_scroll_dir = 0;
}

// ---- the modern camera (view.hpp ModernCamera; project's own rule) ----------------------------

// How far a tick may pull the modern camera up towards the camera band's floor when it lies below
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
    if ((s.live.header.level_flags & 4) != 0) return limit_row;
    const u16 band = s.live.header.camera_band_top_row;
    if (s.slots.player.y > w16((band + 0x0B) << 4)) return limit_row;
    const u32 row = u32{band} + 1u;
    return row < limit_row ? static_cast<u16>(row) : limit_row;
}

// The controller's facts of this tick: the player after this tick's update (so a dragged camera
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
    v.x = s16(p.x);
    v.y = s16(p.y);
    // AirborneFlag after UpdatePlayerCollision: 2 = FinishPlayerLanding ran this tick (a landing
    // on a ground tile, or the platform branch with PlayerOnPlatform, which TryLandOnTerrainEntity
    // sets for any ride, vertical ones included); 1 = in the air; 0 = the hard-landing bounce;
    // FFh = above the map.
    v.grounded = s.per_life.airborne_flag == 2;
    v.flying = s.per_life.player_alt_mode_flag != 0;
    // Not under control: a nested Bounce / Exit / GameOver sequence, or RespawnState, EndSignal or
    // LevelEndMode set (the tick that requested them).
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
    v.lock_x = (s.live.header.level_flags & 2) != 0;
    v.lock_y = (s.live.header.level_flags & 4) != 0;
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
// glide, not by one tick's drag.
void hold_modern_camera(Sim& g) {
    ModernCamera& m = g.st.view.modern;
    m.look = 0;
    m.state.has_subject = false;
    m.state.catch_x = m.state.catch_y = 0;
    m.state.look = 0;
}

// UpdateCameraScroll (MODULE3 cs:5649): nothing while ScrollFollowGate is set (cave rooms).
void update_camera_scroll(Sim& g, bool fixed_step) {
    if (g.st.per_life.scroll_follow_gate != 0) {
        if (g.st.view.modern.active) hold_modern_camera(g);
        return;
    }
    if (g.st.view.modern.active) {
        update_modern_camera(g, fixed_step);
        if ((g.st.live.header.level_flags & 4) != 0) update_vertical_camera(g, fixed_step);
        return;
    }
    if ((g.st.live.header.level_flags & 2) == 0) update_horizontal_camera(g);
    update_vertical_camera(g, fixed_step);
}

}  // namespace

void seed_modern_camera(Sim& g) {
    if (g.st.view.modern.active) update_modern_camera(g, true);
}

// UpdateCameraFixedStep (MODULE3 cs:5634): CameraFixedStep 1 for the call, then 0 again.
void update_camera_fixed_step(Sim& g) { update_camera_scroll(g, true); }

// UpdateCameraFollow (MODULE3 cs:5643): CameraFixedStep 0.
void update_camera_follow(Sim& g) { update_camera_scroll(g, false); }

// UpdateCameraShake (MODULE3 cs:4C30).
void update_camera_shake(Sim& g) {
    GameState& s = g.st;
    const u8 m = s.per_life.shake_magnitude;
    if (m < 1) return;
    if (m == 1) {
        s.per_life.shake_rows = 0;
        return;
    }
    u16 ax = 0;
    if ((lo8(s.per_life.sprite_pass_counter) & 1) != 0) {
        const u8 anim = s.slots.player.current_anim_id;
        if (anim != 5 && anim != 0x20) s.slots.player.y = w16(s.slots.player.y - 3);
        s.per_life.shake_magnitude = b8(s.per_life.shake_magnitude + 1);
        ax = s.per_life.shake_magnitude;
    }
    s.per_life.shake_rows = ax;
}

}  // namespace pre2
