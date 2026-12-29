// Player per-frame update: UpdatePlayer split at its waits (update_player_begin, the life keys in
// input.cpp, update_player_after_pause), glider flight control, the glider sprite (UpdatePlayerRenderSlot,
// recon c/level.c) and the two dead routines of the range (recon c/player.c; player.md 2, 6;
// physics-and-collision.md 2).
#include <cstdlib>

#include "core/trap.hpp"
#include "game/effects.hpp"
#include "game/input.hpp"
#include "game/player.hpp"
#include "game/player_internal.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

namespace {

// The player's X stays inside the 256-tile map, 8 px from either end.
constexpr i16 kMinPlayerX = 8;
constexpr i16 kMaxPlayerX = 256 * 16 - 8;   // exclusive

// Glider mode: the pitch (session.glider_pitch) runs 0..6; 3 is level flight. quirk: it is never
// reset, so a new glider starts at the tilt the last flight left (SessionState::glider_pitch).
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
// frame of the current pitch (tables::kGliderPitchFrames). Below it, the standing and run-up pose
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

}  // namespace

// Original: the head of UpdatePlayer.
void update_player_begin(Sim& g) { set_player_overlay(g, kSlotFree); }

// Original: UpdatePlayer after WaitWhilePaused.
void update_player_after_pause(Sim& g) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    PerLifeBlock& pl = s.per_life;
    poll_input_state(g, true);
    const InputState& in = s.input;

    pl.player.horizontal_input_held = in.held_byte(in.input_left || in.input_right);
    pl.trace_only.vertical_input_held = in.held_byte(in.input_up || in.input_down);   // observed by the trace

    // Right alone turns right, left alone turns left; both or neither keep the facing.
    if (in.input_right) {
        if (!in.input_left && p.facing != 1) {
            p.facing = 1;
            pl.trace_only.state_frame_counter = 0;
        }
    } else if (in.input_left && p.facing != -1) {
        p.facing = -1;
        pl.trace_only.state_frame_counter = 0;
    }

    // The state from the input combination (player.md 2); none during an attack's recovery, the
    // hurt state while the hurt timer is high.
    unsigned combination = unsigned{in.input_right} << 4 | unsigned{in.input_left} << 3 | unsigned{in.input_up} << 2 |
                           unsigned{in.input_down} << 1 | unsigned{in.input_fire};
    if (pl.player.attack_recovery_timer != 0) combination = 0;
    PlayerAnim state = static_cast<PlayerAnim>(tables::kInputAnimTable[combination]);
    const u8 hurt_timer = p.blink;
    s.slots.overlay.blink = hurt_timer;   // the overlay blinks with the body
    if (hurt_timer >= kHurtStateTimer) state = PlayerAnim::Hurt;   // the first half of the hurt blink

    if (p.current_anim_id != state) {
        pl.trace_only.state_frame_counter = 0;
        p.sub_anim_key = kNoIdleVariation;
    }
    pl.trace_only.state_frame_counter = sat_inc16(pl.trace_only.state_frame_counter);

    if (!pl.player.has_glider) {
        dispatch_player_state(g, tables::kStateHandlers[index_of(state)], state, state);
    } else {
        pl.player.flight &= kFlying;   // the dive bit lasts one frame
        if (pl.player.flight != 0) {
            control_glider_flight(g);
        } else {
            if (p.vel_y > kGliderFlightFallSpeed) pl.player.flight = kFlying;
            dispatch_player_state(g, tables::kGliderStateHandlers[index_of(state)], state, glider_script(state));
        }
    }

    // X moves only when the new position stays inside the level (signed compares); speed is kept
    // either way. The classic right edge is that of the furthest camera position (its column + the
    // view's kViewColumns), a 16-bit word as in the original. c/player.c: the widescreen simulation
    // uses the region's authored right edge (pre2_view.logical_right_px) instead. Own rule (not in
    // recon): never left of the classic edge. A locked screen's own right edge is no wall in the
    // original: the player walks or rides through it and the out-of-view rule kills the player.
    const i16 new_x = p.x + pixel_step(p.vel_x);
    const i16 classic_right = wrap16((s.live.header.camera_right_limit_col + kViewColumns) * 16);
    const i16 logical_right = static_cast<i16>(s.view.logical_right_px);
    const i16 right_edge = s.view.has_region() && logical_right > classic_right ? logical_right : classic_right;
    if (new_x < right_edge && new_x >= kMinPlayerX && new_x < kMaxPlayerX) p.x = new_x;
    // Y always moves.
    p.y += pixel_step(p.vel_y);
    update_player_collision(g);
    update_glider_pose(g);
    pl.player.charge_level = sat_dec8(pl.player.charge_level);
    pl.player.attack_recovery_timer = sat_dec8(pl.player.attack_recovery_timer);
    pl.shake.magnitude = sat_dec8(pl.shake.magnitude);
    pl.trace_only.unused_countdown = sat_dec8(pl.trace_only.unused_countdown);   // observed by the trace
    pl.outcome.respawn.tick();
    pl.player.landing_block_timer = sat_dec8(pl.player.landing_block_timer);
    pl.bonus.flash_timer = sat_dec8(pl.bonus.flash_timer);
    pl.world.enemy_transform_timer = sat_dec16(pl.world.enemy_transform_timer);
}

// The glider's look, after collision (Original: UpdatePlayerRenderSlot, recon c/level.c;
// player.md 6). Glider mode only. In flight the body frame shows the speed, or the pitch when it
// is below level; with neither Up nor Down held the pitch relaxes one step toward level; the glider
// sprite is placed from the pose of the body frame.
void update_glider_pose(Sim& g) {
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
            if (pitch >= tables::kGliderPitchFrames.size()) unreachable_quirk("glider pitch past kGliderPitchFrames");
            frame = tables::kGliderPitchFrames[pitch];
        }
        if (mirrored) {
            frame |= kFrameMirror;
            offset_x = -offset_x;
        }
        // The original compares the low byte: the mirror bit is in the high byte, and the overlay
        // frames (77h..7Fh) are below 100h.
        if (s.per_life.player.glider_run_up > kGliderTakeOffRunUp && lo8(frame) < kPitchPoseFrame) ++frame;
        set_player_overlay(g, frame);
        s.slots.overlay.x = p.x + offset_x;
        s.slots.overlay.y = p.y + pose.dy;
        return;
    }
}

}  // namespace pre2
