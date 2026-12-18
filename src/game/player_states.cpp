// Player state handlers (all but the attack), the motion helpers, the dust trail and the respawn
// request (recon c/player.c; player.md 2-3, 5.3, 7; physics-and-collision.md 3-4).
#include <cstdlib>

#include "core/trap.hpp"
#include "game/level.hpp"
#include "game/player.hpp"
#include "game/player_internal.hpp"
#include "game/present.hpp"

namespace pre2 {

namespace {

using tables::PlayerStateHandler;

// Animations chosen by the handlers themselves (AnimSeqPtrTable ids, also their keys; player.md
// 9). The others are the state's own: the key and script index the dispatch passes.
constexpr u8 kAnimJump = 2;
constexpr u8 kAnimOutOfBreath = 0x10;
constexpr u8 kAnimIdleFidget = 0x11;
constexpr u8 kAnimSkid = 0x12;
constexpr u8 kAnimLookAround = 0x13;

// Fixed body frames shown in the air, and the dust frame.
constexpr u8 kFrameFalling = 0x0C;
constexpr u8 kFrameFallingLong = 0x0D;   // from the 12th frame of falling
constexpr u8 kFrameGliderRising = 0x2D;
constexpr u8 kFrameGliderFalling = 0x2E;
constexpr u16 kFrameTrail = 0x35;

// Speed limits (1/16 px per frame) the handlers accelerate toward.
constexpr i16 kRunSpeed = 80;
constexpr i16 kCrouchWalkSpeed = 32;
constexpr i16 kAirSpeed = 80;
constexpr i16 kJumpSpeed = 48;
constexpr i16 kFallSpeed = 192;        // terminal fall speed (the gravity cap)
constexpr i16 kWindFloorSpeed = -96;   // the wind never pushes faster than this to the left

constexpr u8 kJumpArcFrames = 9;       // tables::kJumpArcVelTable; later jump frames fall
constexpr u8 kJumpCooldown = 6;        // frames on the ground before the next jump
constexpr u8 kOutOfBreathTicks = 30;   // run and attack frames that leave the player out of breath
constexpr u8 kRunUpTrailFrame = 23;    // the glider's run-up leaves dust on this frame
constexpr i16 kGliderRunUpSpeed = 64;
constexpr int kSkidSpeed = 8;
constexpr u8 kChargeCap = 48;          // the charge grows by 2 while at most this

// Whether the idle fidget shows at this time: the slow tick counter (18.2 per second) within a
// 512-tick cycle falls in one of the fidget windows (player.md 3, timing.md 7). quirk: the
// original's search runs past the windows into the next table, whose first word is above every
// time: after the last window the result is "no fidget" (tables::kIdleFidgetWindows).
bool idle_fidget_due(u16 slow_ticks) {
    const u16 time_in_cycle = slow_ticks & 0x1FF;
    for (const tables::IdleFidgetWindow& w : tables::kIdleFidgetWindows) {
        if (time_in_cycle < w.start) return false;
        if (time_in_cycle < w.end) return true;
    }
    return false;
}

void update_player_state_idle(Sim& g, u8 script);

// Original: ContinueAttackAnim. While an attack is in progress the other states run the attack
// body with the attack's own key, so the attack script continues.
void continue_attack_anim(Sim& g, u8 script) {
    update_player_state_attack(g, g.st.slots.player.current_anim_id, script);
}

// Standing still with look held (Original: the look branch of UpdatePlayerStateIdle). Unless the
// level fixes the view, the camera pans one step toward the side faced.
void look_around(Sim& g) {
    GameState& s = g.st;
    const PlayerSlot& p = s.slots.player;
    set_player_anim_locked(g, kAnimLookAround, kAnimLookAround);
    advance_player_anim(g);
    if (!s.live.header.level_flags.follows_horizontally() || s.per_life.follow.scroll_follow_gate != 0) return;
    if (look_with_modern_camera(g, body_mirrored(p))) return;
    // c/player.c idle look: the view geometry's idle_look_left / right (2 / 17, measured on the
    // original window centred in a wider view). The player's column in the view is compared
    // unsigned, as in the original: left of the view counts as far right.
    const u16 view_column = static_cast<u16>(tile_of(p.x) - s.camera.camera_col);
    if (!body_mirrored(p)) {
        if (view_column > s.view.geo.idle_look_left) scroll_view_right(g);
    } else {
        if (view_column < s.view.geo.idle_look_right) scroll_view_left(g);
    }
}

// Original: UpdatePlayerStateIdle. State 0; also entered from the refused jump and the crouched
// walk's overspeed, with their own script index (which only the static first frame uses).
void update_player_state_idle(Sim& g, u8 script) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    PerLifeBlock& pl = s.per_life;
    if (pl.player.attack_anim_lock != 0) {
        continue_attack_anim(g, script);
        return;
    }
    pl.player.glider_run_up = 0;
    apply_wind_drift(g);
    apply_player_friction(g);
    if (!pl.player.on_platform && p.vel_y != 0) {
        // in the air: the collision shows the airborne frame; the animation key is kept
        if (pl.player.jump_frame > 4) apply_wind_drift(g);
        return;
    }
    const int speed = std::abs(p.vel_x);
    if (speed >= kSkidSpeed) {
        // sliding the way the body faces: the skid, with dust every fourth frame; sliding
        // backwards: the standing frame
        const bool moving_left = p.vel_x < 0;
        if (body_mirrored(p) == moving_left) {
            set_player_anim_locked(g, kAnimSkid, kAnimSkid);
            advance_player_anim(g);
            maybe_emit_player_trail(g);
        } else {
            show_first_frame_of_script(g, script);
        }
    } else if (speed != 0) {
        show_first_frame_of_script(g, script);
    } else {
        // Standing still. Look is keypad 5, or left and right together (the input bytes ANDed).
        const InputState& in = s.input;
        const bool look_held = in.input_look || (in.input_right && in.input_left);
        if (!look_held && pl.player.action_ticks >= kOutOfBreathTicks) {
            pl.player.action_ticks -= 3;
            set_player_anim_locked(g, kAnimOutOfBreath, kAnimOutOfBreath);
            advance_player_anim(g);
        } else if (look_held && !pl.player.on_platform) {
            look_around(g);
        } else if (idle_fidget_due(s.clocks.slow_tick_count)) {
            set_player_anim_locked(g, kAnimIdleFidget, kAnimIdleFidget);
            advance_player_anim(g);
        } else {
            show_first_frame_of_script(g, script);
        }
    }
    p.current_anim_id = 0;
}

// The jump arc (Original: the body of UpdatePlayerStateJump, also the glider's hop).
void jump_body(Sim& g) {
    PlayerSlot& p = g.st.slots.player;
    PerLifeBlock& pl = g.st.per_life;
    pl.player.on_platform = false;
    const u8 jump_frame = pl.player.jump_frame++;
    if (jump_frame < kJumpArcFrames) {
        i16 lift = tables::kJumpArcVelTable[jump_frame];
        if (pl.player.has_glider) lift >>= 1;   // the glider hops lower (rounding down)
        p.vel_y = p.vel_y + lift;
    } else {
        apply_player_gravity(g, kFallSpeed);
    }
    // quirk: an unsigned compare, so every leftward speed counts as fast and only slows down
    // (physics-and-collision.md 4)
    if (as_unsigned(p.vel_x) < kJumpSpeed) apply_player_acceleration(g, kJumpSpeed);
    else apply_player_friction(g);
    set_player_anim(g, kAnimJump, kAnimJump);
    advance_player_anim(g);
    apply_wind_drift(g);
    apply_wind_drift(g);
}

// Original: UpdatePlayerStateJump. State 2; refused (idle instead) while the jump cooldown runs.
void update_player_state_jump(Sim& g, u8 script) {
    if (g.st.per_life.player.attack_anim_lock != 0) {
        continue_attack_anim(g, script);
        return;
    }
    if (g.st.per_life.player.jump_cooldown != 0) {
        update_player_state_idle(g, script);
        return;
    }
    jump_body(g);
}

// Original: UpdatePlayerAltStateBounce. Glider state 2 (Up): after a long enough run-up the
// glider takes off, else it hops.
void update_player_glider_up(Sim& g) {
    PerLifeBlock& pl = g.st.per_life;
    PlayerSlot& p = g.st.slots.player;
    if (pl.player.glider_run_up < kGliderTakeOffRunUp) {
        jump_body(g);
        return;
    }
    pl.player.flight = kFlying;
    pl.player.glider_lift = kGliderTakeOffLift;
    p.y -= 3;
    pl.player.glider_run_up = 0;
    apply_wind_drift(g);
    apply_wind_drift(g);
}

// Original: UpdatePlayerStateCharge. State 4 (crouch_walk: Down with left or right); charges the club.
void update_player_state_charge(Sim& g, u8 script) {
    GameState& s = g.st;
    if (s.per_life.player.attack_anim_lock != 0) {
        continue_attack_anim(g, script);
        return;
    }
    s.per_life.player.action_ticks = 0;
    s.per_life.player.landing_block_timer = 4;
    increment_charge_level(g);
    const int speed = std::abs(s.slots.player.vel_x);
    if (speed > kCrouchWalkSpeed) {
        update_player_state_idle(g, script);
        return;
    }
    apply_player_acceleration(g, kCrouchWalkSpeed);
    // quirk: the animation key is the speed before the acceleration, not the state 4, so the
    // crouched walk's script restarts while the speed changes (player.md 3)
    set_player_anim(g, static_cast<u8>(speed), script);
    advance_player_anim(g);
}

// Original: UpdatePlayerStateCrouch. State 5; glider states 0 and 3..7 (standing).
void update_player_state_crouch(Sim& g, u8 key, u8 script) {
    GameState& s = g.st;
    if (s.per_life.player.attack_anim_lock != 0) {
        continue_attack_anim(g, script);
        return;
    }
    s.per_life.player.glider_run_up = 0;
    s.per_life.player.landing_block_timer = 4;
    set_player_anim(g, key, script);
    advance_player_anim(g);
    apply_player_friction(g);
    increment_charge_level(g);
}

// Original: UpdatePlayerStateRun. State 1 (both modes); the glider counts its run-up at speed.
void update_player_state_run(Sim& g, u8 key, u8 script) {
    GameState& s = g.st;
    if (s.per_life.player.attack_anim_lock != 0) {
        continue_attack_anim(g, script);
        return;
    }
    // the 16-bit absolute value, compared signed: -32768 stays negative, as in the original
    const i16 speed = wrap16(std::abs(s.slots.player.vel_x));
    if (speed >= kGliderRunUpSpeed && s.per_life.player.has_glider) {
        s.per_life.player.glider_run_up = sat_inc8(s.per_life.player.glider_run_up);
        if (s.per_life.player.glider_run_up == kRunUpTrailFrame) emit_player_trail(g);
    }
    s.per_life.player.action_ticks = sat_inc8(s.per_life.player.action_ticks);
    apply_player_acceleration(g, kRunSpeed);
    apply_wind_drift(g);
    set_player_anim(g, key, script);
    advance_player_anim(g);
}

// Original: UpdatePlayerStateHurt. State 8 (normal mode). Runs even during an attack.
void update_player_state_hurt(Sim& g, u8 script) {
    apply_wind_drift(g);
    apply_player_friction(g);
    // quirk: the animation key is the low byte of the speed after friction, not the state 8
    // (player.md 3)
    set_player_anim(g, lo8(as_unsigned(g.st.slots.player.vel_x)), script);
    advance_player_anim(g);
}

}  // namespace

// Original: the state handler call of UpdatePlayer (StateHandlers / AltStateHandlers).
void dispatch_player_state(Sim& g, PlayerStateHandler handler, u8 key, u8 script) {
    switch (handler) {
    case PlayerStateHandler::UpdatePlayerStateIdle: update_player_state_idle(g, script); return;
    case PlayerStateHandler::UpdatePlayerStateRun: update_player_state_run(g, key, script); return;
    case PlayerStateHandler::UpdatePlayerStateJump: update_player_state_jump(g, script); return;
    case PlayerStateHandler::UpdatePlayerStateAttack: update_player_state_attack(g, key, script); return;
    case PlayerStateHandler::UpdatePlayerStateCharge: update_player_state_charge(g, script); return;
    case PlayerStateHandler::UpdatePlayerStateCrouch: update_player_state_crouch(g, key, script); return;
    case PlayerStateHandler::UpdatePlayerStateHurt: update_player_state_hurt(g, script); return;
    case PlayerStateHandler::UpdatePlayerAltStateBounce: update_player_glider_up(g); return;
    case PlayerStateHandler::BareReturn:
        // quirk: the glider's hurt state has no handler (its table entry is a bare return):
        // nothing happens (player.md 2)
        return;
    }
}

// ---- motion helpers ------------------------------------------------------------------------

// Original: ApplyPlayerAcceleration. While left or right is held the speed grows toward the
// facing by 16 (less on slippery ground: 16 >> motion_shift); either way it is clamped to
// +-speed_limit.
void apply_player_acceleration(Sim& g, i16 speed_limit) {
    PlayerSlot& p = g.st.slots.player;
    i16 push = 0;
    if (g.st.per_life.player.horizontal_input_held != 0) push = p.facing * 16;
    // a shift by 16 or more leaves only the sign, as a shift by 15
    push >>= p.motion_shift > 15 ? 15 : p.motion_shift;
    const i16 speed = p.vel_x + push;
    const i16 min_speed = -speed_limit;
    if (speed >= speed_limit) p.vel_x = speed_limit;
    else if (speed <= min_speed) p.vel_x = min_speed;
    else p.vel_x = speed;
}

// Original: ApplyWindDrift. The wind pushes left by snow_wind / 8 (never negative), and a
// leftward speed beyond kWindFloorSpeed is cut to it; there is no cap to the right.
void apply_wind_drift(Sim& g) {
    PlayerSlot& p = g.st.slots.player;
    p.vel_x -= g.st.per_life.world.snow_wind >> 3;
    if (p.vel_x < kWindFloorSpeed) p.vel_x = kWindFloorSpeed;
}

// Original: ApplyPlayerGravity. The fall speed grows by 16 up to fall_speed_limit (a faster fall
// is cut to it); the glider in flight: by 4, up to an eighth of the limit.
void apply_player_gravity(Sim& g, i16 fall_speed_limit) {
    PlayerSlot& p = g.st.slots.player;
    i16 gravity = 16;
    if (g.st.per_life.player.flight == kFlying) {
        gravity = 4;
        fall_speed_limit >>= 3;
    }
    const i16 speed = p.vel_y + gravity;
    p.vel_y = speed < fall_speed_limit ? speed : fall_speed_limit;
}

// Original: ApplyPlayerFriction. The speed shrinks toward 0 by 12 >> motion_shift (the shift
// count taken modulo 32), keeping its sign.
void apply_player_friction(Sim& g) {
    PlayerSlot& p = g.st.slots.player;
    const bool leftward = p.vel_x < 0;
    const int slowdown = 12 >> (p.motion_shift & 31u);
    int speed = std::abs(p.vel_x);
    speed = speed >= slowdown ? speed - slowdown : 0;
    p.vel_x = wrap16(leftward ? -speed : speed);
}

// Original: ApplyAirMotionAnim. Air control and gravity, then the airborne body frame: the
// glider shows rising or falling; on foot the falling frames show while falling (and arm the
// jump cooldown) unless an attack is in progress.
void apply_air_motion_anim(Sim& g) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    apply_player_acceleration(g, kAirSpeed);
    apply_player_gravity(g, kFallSpeed);
    u8 frame = 0;
    if (s.per_life.player.has_glider) {
        frame = p.vel_y >= 0 ? kFrameGliderFalling : kFrameGliderRising;
    } else {
        if (p.vel_y <= 0) return;
        s.per_life.player.jump_cooldown = kJumpCooldown;
        if (s.per_life.player.attack_anim_lock != 0) return;
        frame = s.per_life.player.fall_counter >= 12 ? kFrameFallingLong : kFrameFalling;
    }
    p.frame = frame | mirror_bit(faces_left(p));
}

// Original: SetPlayerAirborne (AirborneFlag |= 1: on a hero who landed in the same pass, 03h).
void set_player_airborne(Sim& g) {
    GroundContact& contact = g.st.per_life.player.ground_contact;
    contact = static_cast<GroundContact>(static_cast<u8>(contact) | static_cast<u8>(GroundContact::InAir));
}

// Original: BlockPlayerHorizontal (a wall): this frame's X step is undone, even when the X update
// had refused it, and the player stops.
void block_player_horizontal(Sim& g) {
    PlayerSlot& p = g.st.slots.player;
    p.x -= pixel_step(p.vel_x);
    p.vel_x = 0;
}

// Original: IncrementChargeLevel.
void increment_charge_level(Sim& g) {
    u8& charge = g.st.per_life.player.charge_level;
    if (charge <= kChargeCap) charge += 2;
}

// ---- dust trail ----------------------------------------------------------------------------

// Original: MaybeEmitPlayerTrail. Dust on every fourth frame (of the sprite pass counter).
void maybe_emit_player_trail(Sim& g) {
    if ((g.st.per_life.clock.sprite_pass_counter & 3) != 0) return;
    emit_player_trail(g);
}

// Original: EmitPlayerTrail.
void emit_player_trail(Sim& g) { emit_player_trail_at(g, g.st.slots.player.x, g.st.slots.player.y); }

// Original: EmitPlayerTrailAt. A dust record at the ring head; the head steps back one record,
// from the first to the last.
void emit_player_trail_at(Sim& g, i16 x, i16 y) {
    u8& head = g.st.life.popup_ring_head;
    if (head >= kTrailSlots) unreachable_quirk("PopupRingHead outside the trail ring");
    TrailSlot& t = g.st.slots.trail[head];
    t.x = x;
    t.y = y;
    t.frame = kFrameTrail;
    bump_slot_generation(g, kSlotTrail0 + head);   // a ring record handed out (scene.hpp (a))
    head = head == 0 ? kTrailSlots - 1 : head - 1;
}

// ---- respawn and landing tail --------------------------------------------------------------

// Original: TriggerPlayerRespawn.
void trigger_player_respawn(Sim& g) { trigger_player_respawn_core(g); }

// Original: TriggerPlayerRespawnCore.
void trigger_player_respawn_core(Sim& g) {
    GameState& s = g.st;
    if (s.per_life.outcome.respawn.running()) return;
    if (s.game.lives == 0) {
        s.per_life.outcome.game_end = GameEnd::GameOver;
        return;
    }
    --s.game.lives;
    s.life.energy = 0;
    s.per_life.outcome.respawn.start();
}

// Original: FinishPlayerLanding.
void finish_player_landing(Sim& g) {
    PerLifeBlock& pl = g.st.per_life;
    pl.player.jump_cooldown = sat_dec8(pl.player.jump_cooldown);
    pl.player.jump_frame = 0;
    pl.player.ground_contact = GroundContact::Landed;
    pl.player.last_land_y = g.st.slots.player.y;
}

}  // namespace pre2
