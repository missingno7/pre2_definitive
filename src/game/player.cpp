// Player per-frame update: UpdatePlayer split at its waits (update_player_begin /
// update_player_after_pause), glider flight control, the glider sprite (UpdatePlayerRenderSlot,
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

// Glider mode: the pitch (session.glider_pitch) runs 0..6; 3 is level flight.
constexpr u8 kLevelPitch = 3;
constexpr u8 kMaxPitch = 6;
constexpr i16 kGliderClimbSpeed = -64;                      // 4 px per frame upward
constexpr i16 kGliderFlightFallSpeed = 160;                  // falling faster starts flight

// Glider body frames while flying, by horizontal speed; a pitch below level (after Down)
// replaces them with kGliderBodyLowPitch - pitch.
constexpr u16 kGliderBodyFast = 0x30;      // |speed| > 64
constexpr u16 kGliderBodyCruise = 0x31;    // |speed| > 32
constexpr u16 kGliderBodySlow = 0x32;
constexpr u16 kGliderBodyLowPitch = 0x33;

// Glider sprite poses (tables::kGliderPoseTable): an overlay frame from here up stands for the
// frame of the current pitch (tables::kAltPitchFrames). Below it, the standing and run-up pose
// shows the next frame once the run-up is longer than the take-off run-up.
constexpr u16 kPitchPoseFrame = 0x79;

// Flight control in glider mode, instead of the state handler while flying (Original: the
// AltMomentumBlock of UpdatePlayer; player.md 6). Up raises the pitch; while lift is left
// (glider_lift) a pitch of 4 or more climbs at a fixed speed. Up at full pitch while
// falling, or Down, dives. Down lowers the pitch, and at pitch 0..1 the lift refills from the
// horizontal speed.
void control_glider_flight(Sim& g) {
    GameState& s = g.st;
    PerLifeBlock& pl = s.per_life;
    PlayerSlot& p = s.slots.player;
    u8& pitch = s.session.glider_pitch;
    if (s.input.input_up) {
        if (pitch != kMaxPitch) ++pitch;
        else if (p.vel_y > 16) pl.player.flight |= kFlightDive;
        if (pl.player.glider_lift != 0) {
            --pl.player.glider_lift;
            if (pitch >= 4) p.vel_y = kGliderClimbSpeed;
            return;
        }
    }
    if (!s.input.input_down) {
        pl.player.glider_lift = sat_dec8(pl.player.glider_lift);
        return;
    }
    if (pitch != 0) --pitch;
    pl.player.flight |= kFlightDive;
    if (pitch > 1) return;
    // The whole-pixel speed (rounded down before the absolute value, so leftward speeds count one
    // more) is added while the lift is below five times it. Both are bytes in the original: the
    // speed and the product keep their low 8 bits.
    const u8 speed_px = static_cast<u8>(std::abs(pixel_step(p.vel_x)));
    const u8 lift_limit = static_cast<u8>(speed_px * 5);
    if (pl.player.glider_lift < lift_limit) pl.player.glider_lift += speed_px;   // a byte: wraps
}

// The frame metrics of a frame word (frame number below the flag bits).
const tables::FrameMetrics& frame_metrics(u16 frame) {
    const u16 index = frame_number(frame);
    if (index >= tables::kFrameMetrics.size()) unreachable_quirk("TestHitboxOverlapInset: frame past the metrics tables");
    return tables::kFrameMetrics[index];
}

// Dead code, no caller in the original (Original: TestHitboxOverlapInset). Whether two records'
// boxes overlap: centres within 64 px across and 70 px down, the lower record's box top (3 px
// inset) above the upper record's feet, and the leftmost box reaching past the other's left edge
// by half its width. All differences are 16-bit and signed.
[[maybe_unused]] bool test_hitbox_overlap_inset(const SlotHeader& a, const SlotHeader& b) {
    const i16 x_distance = a.x - b.x;
    if (std::abs(x_distance) >= 64) return false;
    const i16 y_distance = a.y - b.y;
    if (std::abs(y_distance) >= 70) return false;
    const bool a_is_lower = a.y >= b.y;
    const SlotHeader& lower = a_is_lower ? a : b;
    const i16 upper_y = a_is_lower ? b.y : a.y;
    const i16 lower_top = lower.y - (frame_metrics(lower.frame).height - 3);
    if (lower_top >= upper_y) return false;
    const i16 a_left = a.x - frame_metrics(a.frame).hot_x;
    const i16 b_left = b.x - frame_metrics(b.frame).hot_x;
    const bool a_is_left = b_left >= a_left;
    const i16 left = a_is_left ? a_left : b_left;
    const i16 right = a_is_left ? b_left : a_left;
    const i16 half_width = (a_is_left ? frame_metrics(a.frame) : frame_metrics(b.frame)).width >> 1;
    const i16 left_reach = left + half_width;
    return left_reach > right;
}

// Dead code, no caller (Original: GetFacingFrontX): the X just in front of a record, 12 px to the
// right, or 10 px to the left when its sprite is mirrored.
[[maybe_unused]] i16 get_facing_front_x(const SlotHeader& r) {
    return wrap16(body_mirrored(r) ? r.x - 10 : r.x + 12);
}

}  // namespace

// Original: the head of UpdatePlayer.
bool update_player_begin(Sim& g) {
    GameState& s = g.st;
    set_player_sprite(g, kSlotFree);
    if (!s.per_life.outcome.respawn.running() && s.input.key_down_table[key_index(Key::F1)] != 0) {
        // F1: give up this life, respawning at this frame's end. With no life left the request
        // only ends the game, and the countdown wraps from 0 to FFh.
        trigger_player_respawn(g);
        s.per_life.outcome.respawn.skip_frame();
        return false;
    }
    if (s.input.key_down_table[key_index(Key::F2)] != 0) {
        // F2: abandon the game. The original then waits while F2 is up; it was just seen down
        // and no key byte arrives in between, so the wait never runs.
        s.per_life.outcome.game_end = GameEnd::GameOver;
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

    pl.player.horizontal_input_held = in.held_byte(in.input_left || in.input_right);
    pl.player.vertical_input_held = in.held_byte(in.input_up || in.input_down);

    // Right alone turns right, left alone turns left; both or neither keep the facing.
    if (in.input_right) {
        if (!in.input_left && p.facing != 1) {
            p.facing = 1;
            pl.player.state_frame_counter = 0;
        }
    } else if (in.input_left && p.facing != -1) {
        p.facing = -1;
        pl.player.state_frame_counter = 0;
    }

    // The state from the input combination (player.md 2); none during an attack's recovery, the
    // hurt state while the hurt timer is high.
    unsigned combination = unsigned{in.input_right} << 4 | unsigned{in.input_left} << 3 | unsigned{in.input_up} << 2 |
                           unsigned{in.input_down} << 1 | unsigned{in.input_fire};
    if (pl.player.attack_recovery_timer != 0) combination = 0;
    u8 state = tables::kInputAnimTable[combination];
    const u8 hurt_timer = p.blink;
    s.slots.attack.blink = hurt_timer;   // the player sprite blinks with the body
    if (hurt_timer >= kHurtStateTimer) state = kStateHurt;

    if (p.current_anim_id != state) {
        pl.player.state_frame_counter = 0;
        p.sub_anim_key = 0;
    }
    pl.player.state_frame_counter = sat_inc16(pl.player.state_frame_counter);

    if (!pl.player.has_glider) {
        dispatch_player_state(g, tables::kStateHandlers[state], state, state);
    } else {
        pl.player.flight &= kFlying;   // the dive bit lasts one frame
        if (pl.player.flight != 0) {
            control_glider_flight(g);
        } else {
            if (p.vel_y > kGliderFlightFallSpeed) pl.player.flight = kFlying;
            dispatch_player_state(g, tables::kAltStateHandlers[state], state, static_cast<u8>(state + kGliderScripts));
        }
    }

    // X moves only when the new position stays inside the level (signed compares); speed is kept
    // either way. The classic right edge is that of the furthest camera position (its column + the
    // view's 20 columns), a 16-bit word as in the original. c/player.c: the widescreen simulation
    // uses the region's authored right edge (pre2_view.logical_right_px) instead. Own rule (not in
    // recon): never left of the classic edge. A locked screen's own right edge is no wall in the
    // original: the player walks or rides through it and the out-of-view rule kills the player.
    const i16 new_x = p.x + pixel_step(p.vel_x);
    const i16 classic_right = wrap16((s.live.header.camera_right_limit_col + 20) * 16);
    const i16 logical_right = static_cast<i16>(s.view.logical_right_px);
    const i16 right_edge = s.view.has_region() && logical_right > classic_right ? logical_right : classic_right;
    if (new_x < right_edge && new_x >= kMinPlayerX && new_x < kMaxPlayerX) p.x = new_x;
    // Y always moves.
    p.y += pixel_step(p.vel_y);
    update_player_collision(g);
    update_player_render_slot(g);
    pl.player.charge_level = sat_dec8(pl.player.charge_level);
    pl.player.attack_recovery_timer = sat_dec8(pl.player.attack_recovery_timer);
    pl.shake.magnitude = sat_dec8(pl.shake.magnitude);
    pl.player.unused_countdown = sat_dec8(pl.player.unused_countdown);
    pl.outcome.respawn.tick();
    pl.player.landing_block_timer = sat_dec8(pl.player.landing_block_timer);
    pl.bonus.flash_timer = sat_dec8(pl.bonus.flash_timer);
    pl.world.enemy_transform_timer = sat_dec16(pl.world.enemy_transform_timer);
}

// The glider's look, after collision (Original: UpdatePlayerRenderSlot, recon c/level.c;
// player.md 6). Glider mode only. In flight the body frame shows the speed, or the pitch when it
// is below level; with neither Up nor Down held the pitch relaxes one step toward level; the glider
// sprite is placed from the pose of the body frame.
void update_player_render_slot(Sim& g) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    if (!s.per_life.player.has_glider) return;
    u8& pitch = s.session.glider_pitch;
    if (s.per_life.player.flight != 0) {
        const int speed = std::abs(p.vel_x);
        u16 body = speed > 64 ? kGliderBodyFast : speed > 32 ? kGliderBodyCruise : kGliderBodySlow;
        if (pitch < kLevelPitch) body = kGliderBodyLowPitch - pitch;
        p.frame = mirror_bit(p.mirrored()) | body;
    }
    const u16 body_key = p.frame_number();
    const bool mirrored = body_mirrored(p);
    if (!s.input.input_up && !s.input.input_down) {
        if (pitch < kLevelPitch) ++pitch;
        else if (pitch > kLevelPitch) --pitch;
    }
    // The pose list ends with key 0 in the original, which no body frame matches.
    for (const tables::GliderPoseRow& pose : tables::kGliderPoseTable) {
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
        if (s.per_life.player.glider_run_up > kGliderTakeOffRunUp && (frame & 0xFF) < kPitchPoseFrame) ++frame;
        set_player_sprite(g, frame);
        s.slots.attack.x = p.x + offset_x;
        s.slots.attack.y = p.y + pose.dy;
        return;
    }
}

}  // namespace pre2
