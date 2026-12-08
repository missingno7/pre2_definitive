// Player per-frame update: UpdatePlayer split at its waits (update_player_begin /
// update_player_after_pause), the alt-mode momentum block, the alt-mode render slot
// (UpdatePlayerRenderSlot, recon c/level.c) and the two dead routines of the range
// (recon c/player.c; MODULE3 cs:5850..5A8C; player.md 2, 6; physics-and-collision.md 2).
#include <utility>

#include "core/trap.hpp"
#include "game/input.hpp"
#include "game/player.hpp"
#include "game/player_internal.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

namespace {

constexpr unsigned kScanF1 = 0x3B;   // KeyDownF1
constexpr unsigned kScanF2 = 0x3C;   // KeyDownF2

// AltMomentumBlock (UpdatePlayer loc_5977): runs instead of the state handler while
// PlayerAirFlags bit 0 is set (player.md 6).
void alt_momentum_block(Sim& g) {
    GameState& s = g.st;
    PerLifeBlock& pl = s.per_life;
    u8& step = s.session.alt_momentum_step;
    if (s.input.input_up != 0) {
        if (step != 6) step = static_cast<u8>(step + 1);
        else if (s16(s.slots.player.vel_y) > 0x10) pl.player_air_flags |= 2;
        if (pl.momentum_counter != 0) {
            pl.momentum_counter = static_cast<u8>(pl.momentum_counter - 1);
            if (step >= 4) s.slots.player.vel_y = 0xFFC0;
            return;
        }
    }
    if (s.input.input_down == 0) {
        pl.momentum_counter = sat_dec8(pl.momentum_counter);
        return;
    }
    if (step != 0) step = static_cast<u8>(step - 1);
    pl.player_air_flags |= 2;
    if (step > 1) return;
    // |PlayerVelX sar 4| (sar first: leftward speeds floor one unit further)
    const u8 lo = lo8(abs16(sar16(s.slots.player.vel_x, 4)));
    const u8 prod = static_cast<u8>(lo * 5);   // mul ah: AL = low byte of lo * 5
    if (pl.momentum_counter < prod) pl.momentum_counter = static_cast<u8>(pl.momentum_counter + lo);
}

// TestHitboxOverlapInset (MODULE3 cs:66D3): dead code, no caller in the original. Overlap of two
// records (|dx| < 40h, |dy| < 46h, then the frame boxes); true = CF set.
[[maybe_unused]] bool test_hitbox_overlap_inset(const SlotHeader& si, const SlotHeader& di) {
    const auto metrics = [](u16 frame) -> const tables::FrameMetrics& {
        const u16 index = frame & kFrameNumberMask;
        if (index >= tables::kFrameMetrics.size()) unreachable_quirk("TestHitboxOverlapInset: frame past the metrics tables");
        return tables::kFrameMetrics[index];
    };
    u16 ax = abs16(w16(si.x - di.x));
    if (ax >= 0x40) return false;
    ax = abs16(w16(si.y - di.y));
    if (ax >= 0x46) return false;
    ax = si.y;
    u16 dx = di.y;
    u16 bx = si.frame;
    if (s16(ax) < s16(dx)) {
        std::swap(ax, dx);
        bx = di.frame;
    }
    ax = w16(ax - w16(metrics(bx).height - 3));
    if (s16(ax) >= s16(dx)) return false;
    dx = w16(si.x - metrics(si.frame).hot_x);
    ax = w16(di.x - metrics(di.frame).hot_x);
    u16 bl = static_cast<u16>(metrics(di.frame).width >> 1);
    if (s16(ax) >= s16(dx)) {
        std::swap(ax, dx);
        bl = static_cast<u16>(metrics(si.frame).width >> 1);
    }
    ax = w16(ax + bl);
    return s16(ax) > s16(dx);
}

// GetFacingFrontX (MODULE3): dead code, no caller. X + 0Ch, or X - 0Ah when mirrored.
[[maybe_unused]] u16 get_facing_front_x(const SlotHeader& si) {
    const u16 dx = (si.flags() & 0x80) != 0 ? 0xFFF6 : 0x000C;
    return w16(si.x + dx);
}

}  // namespace

// UpdatePlayer head (MODULE3 cs:5850..loc_589A).
bool update_player_begin(Sim& g) {
    GameState& s = g.st;
    set_player_sprite(g, kSlotFree);
    if (s.per_life.respawn_state == 0 && s.input.key_down_table[kScanF1] != 0) {
        trigger_player_respawn(g);
        // with no life left the request only sets EndSignal and RespawnState wraps to FFh
        s.per_life.respawn_state = static_cast<u8>(s.per_life.respawn_state - 1);
        return false;   // jmp loc_5A8C
    }
    if (s.input.key_down_table[kScanF2] != 0) {
        // loc_587C: EndSignal = 1. The spin at loc_5888 waits while KeyDownF2 is zero: it was
        // just seen set and no keyboard byte arrives between the two reads, so it never spins.
        s.per_life.end_signal = 1;
        return false;
    }
    return true;
}

// UpdatePlayer after WaitWhilePaused (MODULE3 cs:58A0..5A8C).
void update_player_after_pause(Sim& g) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    PerLifeBlock& pl = s.per_life;
    poll_input_state(g);
    const InputState& in = s.input;

    pl.horizontal_input_held = static_cast<u8>(in.input_left | in.input_right);
    pl.vertical_input_held = static_cast<u8>(in.input_up | in.input_down);

    if (in.input_right != 0) {
        if (in.input_left == 0 && p.facing != 0x0001) {
            p.facing = 0x0001;
            pl.state_frame_counter = 0;
        }
    } else {
        if (in.input_left != 0 && p.facing != 0xFFFF) {
            p.facing = 0xFFFF;
            pl.state_frame_counter = 0;
        }
    }

    // state index R<<4 | L<<3 | U<<2 | D<<1 | F (bit 0 of each input byte)
    unsigned index = 0;
    index = (index << 1) | (in.input_right & 1u);
    index = (index << 1) | (in.input_left & 1u);
    index = (index << 1) | (in.input_up & 1u);
    index = (index << 1) | (in.input_down & 1u);
    index = (index << 1) | (in.input_fire & 1u);
    if (pl.attack_recovery_timer != 0) index = 0;
    u8 al = tables::kInputAnimTable[index];
    const u8 hurt = p.blink;              // PlayerHurtTimer
    s.slots.attack.blink = hurt;          // PlayerOverlayBlink
    if (hurt >= 0x16) al = 8;

    if (p.current_anim_id != al) {
        pl.state_frame_counter = 0;
        p.sub_anim_key = 0;
    }
    pl.state_frame_counter = sat_inc16(pl.state_frame_counter);

    if (pl.player_alt_mode_flag == 0) {
        dispatch_player_state(g, tables::kStateHandlers[al], al, al);
    } else {
        // BX + 40h: AltStateHandlers, and AnimSeqPtrTable entries 20h..
        const u8 seq = static_cast<u8>(al + 0x20);
        pl.player_air_flags &= 1;
        if (pl.player_air_flags != 0) {
            alt_momentum_block(g);   // the handler call is skipped
        } else {
            if (s16(p.vel_y) > 0xA0) pl.player_air_flags = 1;
            dispatch_player_state(g, tables::kAltStateHandlers[al], al, seq);
        }
    }

    // X integrate: committed only inside the window (signed compares)
    const u16 ax = w16(sar16(p.vel_x, 4) + p.x);
    // c/player.c: the widescreen simulation's limit is the region's authored world-right edge
    // (pre2_view.logical_right_px), not the camera limit + the view's 20 columns. Own rule (not
    // in recon): never left of the original's limit. A locked screen's own right edge is no
    // wall in the original: the player walks or rides through it and the out-of-view rule
    // kills him.
    const u16 classic_lim = w16((s.live.header.camera_right_limit_col + 0x14) << 4);
    const u16 lim = s.view.variant && s16(s.view.logical_right_px) > s16(classic_lim) ? s.view.logical_right_px : classic_lim;
    if (s16(lim) > s16(ax) && s16(ax) >= 8 && s16(ax) < 0x0FF8) p.x = ax;
    // Y integrate, unconditional
    p.y = w16(p.y + sar16(p.vel_y, 4));
    update_player_collision(g);
    update_player_render_slot(g);
    pl.charge_level = sat_dec8(pl.charge_level);
    pl.attack_recovery_timer = sat_dec8(pl.attack_recovery_timer);
    pl.shake_magnitude = sat_dec8(pl.shake_magnitude);
    pl.unused_countdown = sat_dec8(pl.unused_countdown);
    pl.respawn_state = sat_dec8(pl.respawn_state);
    pl.landing_block_timer = sat_dec8(pl.landing_block_timer);
    pl.bonus_flash_timer = sat_dec8(pl.bonus_flash_timer);
    pl.enemy_transform_timer = sat_dec16(pl.enemy_transform_timer);
}

// UpdatePlayerRenderSlot (MODULE3 cs:484E, recon c/level.c): alt mode only. Flying: the body
// frame from the speed and the pitch; the pitch relaxes toward 3; the overlay pose from the pose
// table (player.md 6).
void update_player_render_slot(Sim& g) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    if (s.per_life.player_alt_mode_flag == 0) return;
    u8& step = s.session.alt_momentum_step;
    if (s.per_life.player_air_flags != 0) {
        p.frame &= kFrameMirror;
        u16 dx = 0x30;
        const u16 ax = abs16(p.vel_x);
        if (ax <= 0x40) {
            ++dx;
            if (ax <= 0x20) ++dx;
        }
        if (step < 3) dx = static_cast<u16>(0x33 - step);
        p.frame |= dx;
    }
    const u16 key = p.frame & kFrameNumberMask;
    const u8 flags_hi = p.flags();
    u8 delta = static_cast<u8>(s.input.input_up | s.input.input_down);
    if (delta == 0) {
        delta = 1;
        if (step != 3) {
            if (step >= 3) delta = 0xFF;
            step = static_cast<u8>(step + delta);
        }
    }
    // the pose rows end with key 0 (ds:7B7D), which no body key reaches
    for (const tables::AltPoseRow& row : tables::kAltPoseTable) {
        if (row.body_key != key) continue;
        i16 cx = row.dx;
        u16 frame = row.overlay_frame;
        if (frame >= 0x79) {
            if (step >= tables::kAltPitchFrames.size()) unreachable_quirk("AltMomentumStep past AltPitchFrames");
            frame = tables::kAltPitchFrames[step];
        }
        if ((flags_hi & 0x80) != 0) {
            frame = static_cast<u16>(frame | 0x8000);
            cx = static_cast<i16>(-cx);
        }
        if (s.per_life.stroke_counter > 0x18 && lo8(frame) < 0x79) frame = w16(frame + 1);
        set_player_sprite(g, frame);
        s.slots.attack.x = w16(p.x + cx);
        s.slots.attack.y = w16(p.y + row.dy);
        return;
    }
}

}  // namespace pre2
