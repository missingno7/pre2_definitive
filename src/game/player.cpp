// Player per-frame update: UpdatePlayer split at its waits (update_player_begin /
// update_player_after_pause), vehicle flight control, the vehicle sprite (UpdatePlayerRenderSlot,
// recon c/level.c) and the two dead routines of the range (recon c/player.c; player.md 2, 6;
// physics-and-collision.md 2).
#include <cstdlib>

#include "core/keys.hpp"
#include "core/trap.hpp"
#include "game/input.hpp"
#include "game/player.hpp"
#include "game/player_internal.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

namespace {

// The player hurt timer (the body's blink countdown) starts at 44 on a hit; while it is still at
// 22 or more the hurt state overrides the input (player.md 1.1).
constexpr u8 kHurtStateTimer = 22;

// The player's X stays inside the 256-tile map, 8 px from either end.
constexpr i16 kMinPlayerX = 8;
constexpr i16 kMaxPlayerX = 256 * 16 - 8;   // exclusive

// Vehicle mode: the pitch (session.alt_momentum_step) runs 0..6; 3 is level flight.
constexpr u8 kLevelPitch = 3;
constexpr u8 kMaxPitch = 6;
constexpr u16 kVehicleClimbSpeed = static_cast<u16>(-64);   // 4 px per frame upward
constexpr i16 kVehicleFlightFallSpeed = 160;                 // falling faster starts flight

// Vehicle body frames while flying, by horizontal speed; a pitch below level (after Down)
// replaces them with kVehicleBodyLowPitch - pitch.
constexpr u16 kVehicleBodyFast = 0x30;     // |speed| > 64
constexpr u16 kVehicleBodyCruise = 0x31;   // |speed| > 32
constexpr u16 kVehicleBodySlow = 0x32;
constexpr u16 kVehicleBodyLowPitch = 0x33;

// Vehicle sprite poses (tables::kAltPoseTable): an overlay frame from here up stands for the
// frame of the current pitch (tables::kAltPitchFrames). Below it, the standing and run-up pose
// shows the next frame once the run-up is longer than the take-off run-up.
constexpr u16 kPitchPoseFrame = 0x79;

// Flight control in vehicle mode, instead of the state handler while flying (Original: the
// AltMomentumBlock of UpdatePlayer; player.md 6). Up raises the pitch; while lift is left
// (momentum_counter) a pitch of 4 or more climbs at a fixed speed. Up at full pitch while
// falling, or Down, dives. Down lowers the pitch, and at pitch 0..1 the lift refills from the
// horizontal speed.
void control_vehicle_flight(Sim& g) {
    GameState& s = g.st;
    PerLifeBlock& pl = s.per_life;
    PlayerSlot& p = s.slots.player;
    u8& pitch = s.session.alt_momentum_step;
    if (s.input.input_up != 0) {
        if (pitch != kMaxPitch) ++pitch;
        else if (vel_y_of(p) > 16) pl.player_air_flags |= kFlightDive;
        if (pl.momentum_counter != 0) {
            --pl.momentum_counter;
            if (pitch >= 4) p.vel_y = kVehicleClimbSpeed;
            return;
        }
    }
    if (s.input.input_down == 0) {
        pl.momentum_counter = sat_dec8(pl.momentum_counter);
        return;
    }
    if (pitch != 0) --pitch;
    pl.player_air_flags |= kFlightDive;
    if (pitch > 1) return;
    // The whole-pixel speed (rounded down before the absolute value, so leftward speeds count one
    // more) is added while the lift is below five times it. Both are bytes in the original: the
    // speed and the product keep their low 8 bits.
    const u8 speed_px = static_cast<u8>(std::abs(pixel_step(vel_x_of(p))));
    const u8 lift_limit = static_cast<u8>(speed_px * 5);
    if (pl.momentum_counter < lift_limit) pl.momentum_counter += speed_px;   // a byte: wraps
}

// The frame metrics of a frame word (frame number below the flag bits).
const tables::FrameMetrics& frame_metrics(u16 frame) {
    const u16 index = frame & kFrameNumberMask;
    if (index >= tables::kFrameMetrics.size()) unreachable_quirk("TestHitboxOverlapInset: frame past the metrics tables");
    return tables::kFrameMetrics[index];
}

// Dead code, no caller in the original (Original: TestHitboxOverlapInset). Whether two records'
// boxes overlap: centres within 64 px across and 70 px down, the lower record's box top (3 px
// inset) above the upper record's feet, and the leftmost box reaching past the other's left edge
// by half its width. All differences are 16-bit and signed.
[[maybe_unused]] bool test_hitbox_overlap_inset(const SlotHeader& a, const SlotHeader& b) {
    const i16 x_distance = x_of(a) - x_of(b);
    if (std::abs(x_distance) >= 64) return false;
    const i16 y_distance = y_of(a) - y_of(b);
    if (std::abs(y_distance) >= 70) return false;
    const bool a_is_lower = y_of(a) >= y_of(b);
    const SlotHeader& lower = a_is_lower ? a : b;
    const i16 upper_y = a_is_lower ? y_of(b) : y_of(a);
    const i16 lower_top = y_of(lower) - (frame_metrics(lower.frame).height - 3);
    if (lower_top >= upper_y) return false;
    const i16 a_left = x_of(a) - frame_metrics(a.frame).hot_x;
    const i16 b_left = x_of(b) - frame_metrics(b.frame).hot_x;
    const bool a_is_left = b_left >= a_left;
    const i16 left = a_is_left ? a_left : b_left;
    const i16 right = a_is_left ? b_left : a_left;
    const i16 half_width = (a_is_left ? frame_metrics(a.frame) : frame_metrics(b.frame)).width >> 1;
    const i16 left_reach = left + half_width;
    return left_reach > right;
}

// Dead code, no caller (Original: GetFacingFrontX): the X just in front of a record, 12 px to the
// right, or 10 px to the left when its sprite is mirrored.
[[maybe_unused]] u16 get_facing_front_x(const SlotHeader& r) {
    return body_mirrored(r) ? r.x - 10 : r.x + 12;
}

}  // namespace

// Original: the head of UpdatePlayer.
bool update_player_begin(Sim& g) {
    GameState& s = g.st;
    set_player_sprite(g, kSlotFree);
    if (s.per_life.respawn_state == 0 && s.input.key_down_table[key_index(Key::F1)] != 0) {
        // F1: give up this life. With no life left the request only ends the game, and the
        // respawn state wraps from 0 to FFh.
        trigger_player_respawn(g);
        --s.per_life.respawn_state;
        return false;
    }
    if (s.input.key_down_table[key_index(Key::F2)] != 0) {
        // F2: abandon the game. The original then waits while F2 is up; it was just seen down
        // and no key byte arrives in between, so the wait never runs.
        s.per_life.end_signal = 1;
        return false;
    }
    return true;
}

// Original: UpdatePlayer after WaitWhilePaused.
void update_player_after_pause(Sim& g) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    PerLifeBlock& pl = s.per_life;
    poll_input_state(g);
    const InputState& in = s.input;

    pl.horizontal_input_held = in.input_left | in.input_right;
    pl.vertical_input_held = in.input_up | in.input_down;

    // Right alone turns right, left alone turns left; both or neither keep the facing.
    if (in.input_right != 0) {
        if (in.input_left == 0 && p.facing != 0x0001) {
            p.facing = 0x0001;
            pl.state_frame_counter = 0;
        }
    } else if (in.input_left != 0 && p.facing != 0xFFFF) {
        p.facing = 0xFFFF;
        pl.state_frame_counter = 0;
    }

    // The state from the input combination (player.md 2); none during an attack's recovery, the
    // hurt state while the hurt timer is high.
    unsigned combination = (in.input_right & 1u) << 4 | (in.input_left & 1u) << 3 | (in.input_up & 1u) << 2 |
                           (in.input_down & 1u) << 1 | (in.input_fire & 1u);
    if (pl.attack_recovery_timer != 0) combination = 0;
    u8 state = tables::kInputAnimTable[combination];
    const u8 hurt_timer = p.blink;
    s.slots.attack.blink = hurt_timer;   // the player sprite blinks with the body
    if (hurt_timer >= kHurtStateTimer) state = kStateHurt;

    if (p.current_anim_id != state) {
        pl.state_frame_counter = 0;
        p.sub_anim_key = 0;
    }
    pl.state_frame_counter = sat_inc16(pl.state_frame_counter);

    if (pl.player_alt_mode_flag == 0) {
        dispatch_player_state(g, tables::kStateHandlers[state], state, state);
    } else {
        pl.player_air_flags &= kFlying;   // the dive bit lasts one frame
        if (pl.player_air_flags != 0) {
            control_vehicle_flight(g);
        } else {
            if (vel_y_of(p) > kVehicleFlightFallSpeed) pl.player_air_flags = kFlying;
            dispatch_player_state(g, tables::kAltStateHandlers[state], state, static_cast<u8>(state + kVehicleScripts));
        }
    }

    // X moves only when the new position stays inside the level (signed compares); speed is kept
    // either way. The classic right edge is that of the furthest camera position (its column + the
    // view's 20 columns), a 16-bit word as in the original. c/player.c: the widescreen simulation
    // uses the region's authored right edge (pre2_view.logical_right_px) instead. Own rule (not in
    // recon): never left of the classic edge. A locked screen's own right edge is no wall in the
    // original: the player walks or rides through it and the out-of-view rule kills the player.
    const i16 new_x = x_of(p) + pixel_step(vel_x_of(p));
    const i16 classic_right = static_cast<i16>((s.live.header.camera_right_limit_col + 20) * 16);
    const i16 logical_right = static_cast<i16>(s.view.logical_right_px);
    const i16 right_edge = s.view.variant && logical_right > classic_right ? logical_right : classic_right;
    if (new_x < right_edge && new_x >= kMinPlayerX && new_x < kMaxPlayerX) p.x = new_x;
    // Y always moves.
    p.y = y_of(p) + pixel_step(vel_y_of(p));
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

// The vehicle's look, after collision (Original: UpdatePlayerRenderSlot, recon c/level.c;
// player.md 6). Vehicle mode only. In flight the body frame shows the speed, or the pitch when it
// is below level; with neither Up nor Down held the pitch relaxes one step toward level; the vehicle
// sprite is placed from the pose of the body frame.
void update_player_render_slot(Sim& g) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    if (s.per_life.player_alt_mode_flag == 0) return;
    u8& pitch = s.session.alt_momentum_step;
    if (s.per_life.player_air_flags != 0) {
        const int speed = std::abs(vel_x_of(p));
        u16 body = speed > 64 ? kVehicleBodyFast : speed > 32 ? kVehicleBodyCruise : kVehicleBodySlow;
        if (pitch < kLevelPitch) body = kVehicleBodyLowPitch - pitch;
        p.frame = (p.frame & kFrameMirror) | body;
    }
    const u16 body_key = p.frame & kFrameNumberMask;
    const bool mirrored = body_mirrored(p);
    if ((s.input.input_up | s.input.input_down) == 0) {
        if (pitch < kLevelPitch) ++pitch;
        else if (pitch > kLevelPitch) --pitch;
    }
    // The pose list ends with key 0 in the original, which no body frame matches.
    for (const tables::AltPoseRow& pose : tables::kAltPoseTable) {
        if (pose.body_key != body_key) continue;
        i16 offset_x = pose.dx;
        u16 frame = pose.overlay_frame;
        if (frame >= kPitchPoseFrame) {
            if (pitch >= tables::kAltPitchFrames.size()) unreachable_quirk("AltMomentumStep past AltPitchFrames");
            frame = tables::kAltPitchFrames[pitch];
        }
        if (mirrored) {
            frame |= kFrameMirror;
            offset_x = -offset_x;
        }
        if (s.per_life.stroke_counter > kVehicleTakeOffRunUp && (frame & 0xFF) < kPitchPoseFrame) ++frame;
        set_player_sprite(g, frame);
        s.slots.attack.x = x_of(p) + offset_x;
        s.slots.attack.y = y_of(p) + pose.dy;
        return;
    }
}

}  // namespace pre2
