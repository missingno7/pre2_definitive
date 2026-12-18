// Player state handlers (all but the attack), the motion helpers, the dust trail and the respawn
// request (recon c/player.c; player.md 2-3, 5.3, 7; physics-and-collision.md 3-4).
#include <cstdlib>

#include "core/trap.hpp"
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
constexpr u8 kAnimGlance = 0x11;
constexpr u8 kAnimSkid = 0x12;
constexpr u8 kAnimLookAround = 0x13;

// Fixed body frames shown in the air, and the dust frame.
constexpr u8 kFrameFalling = 0x0C;
constexpr u8 kFrameFallingLong = 0x0D;   // from the 12th frame of falling
constexpr u8 kFrameVehicleRising = 0x2D;
constexpr u8 kFrameVehicleFalling = 0x2E;
constexpr u16 kFrameTrail = 0x35;

// Speed limits (1/16 px per frame) the handlers accelerate toward.
constexpr i16 kRunSpeed = 80;
constexpr i16 kCrawlSpeed = 32;
constexpr i16 kAirSpeed = 80;
constexpr i16 kJumpSpeed = 48;
constexpr i16 kFallSpeed = 192;        // terminal fall speed (the gravity cap)
constexpr i16 kWindFloorSpeed = -96;   // the wind never pushes faster than this to the left

constexpr u8 kJumpArcFrames = 9;       // tables::kJumpArcVelTable; later jump frames fall
constexpr u8 kJumpCooldown = 6;        // frames on the ground before the next jump
constexpr u8 kOutOfBreathTicks = 30;   // run and attack frames that leave the player out of breath
constexpr u8 kRunUpTrailFrame = 23;    // the vehicle's run-up leaves dust on this frame
constexpr i16 kVehicleRunUpSpeed = 64;
constexpr int kSkidSpeed = 8;
constexpr u8 kChargeCap = 48;          // the charge grows by 2 while at most this

// Whether the idle glance shows at this time: the slow tick counter (18.2 per second) within a
// 512-tick cycle falls in one of the glance windows (player.md 3, timing.md 7). quirk: the
// original's search runs past the windows into the next table, whose first word is above every
// time: after the last window the result is "no glance" (tables::kIdleGlanceWindows).
bool idle_glance_due(u16 slow_ticks) {
    const u16 time_in_cycle = slow_ticks & 0x1FF;
    for (const tables::IdleGlanceWindow& w : tables::kIdleGlanceWindows) {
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
    if ((s.live.header.level_flags & 2) != 0 || s.per_life.scroll_follow_gate != 0) return;
    if (s.view.modern.active) {
        // The modern camera (project's own rule): the look-around is asked of its controller, in
        // the direction faced; the camera step pans.
        s.view.modern.look = body_mirrored(p) ? i8{-1} : i8{1};
        return;
    }
    // c/player.c idle look: the view geometry's idle_look_left / right (2 / 17, measured on the
    // original window centred in a wider view). The player's column in the view is compared
    // unsigned, as in the original: left of the view counts as far right.
    const u16 view_column = static_cast<u16>(tile_of(x_of(p)) - s.camera.camera_col);
    if (!body_mirrored(p)) {
        if (view_column > s.view.geo.idle_look_left) scroll_view_right(g);
    } else {
        if (view_column < s.view.geo.idle_look_right) scroll_view_left(g);
    }
}

// Original: UpdatePlayerStateIdle. State 0; also entered from the refused jump and the crawl
// overspeed, with their own script index (which only the static first frame uses).
void update_player_state_idle(Sim& g, u8 script) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    PerLifeBlock& pl = s.per_life;
    if (pl.attack_anim_lock != 0) {
        continue_attack_anim(g, script);
        return;
    }
    pl.stroke_counter = 0;
    apply_wind_drift(g);
    apply_player_friction(g);
    if (pl.player_on_platform == 0 && p.vel_y != 0) {
        // in the air: the collision shows the airborne frame; the animation key is kept
        if (pl.jump_frame > 4) apply_wind_drift(g);
        return;
    }
    const int speed = std::abs(vel_x_of(p));
    if (speed >= kSkidSpeed) {
        // sliding the way the body faces: the skid, with dust every fourth frame; sliding
        // backwards: the standing frame
        const bool moving_left = vel_x_of(p) < 0;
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
        const bool look_held = in.input_look != 0 || (in.input_right & in.input_left) != 0;
        if (!look_held && pl.player_action_ticks >= kOutOfBreathTicks) {
            pl.player_action_ticks -= 3;
            set_player_anim_locked(g, kAnimOutOfBreath, kAnimOutOfBreath);
            advance_player_anim(g);
        } else if (look_held && pl.player_on_platform == 0) {
            look_around(g);
        } else if (idle_glance_due(s.clocks.slow_tick_count)) {
            set_player_anim_locked(g, kAnimGlance, kAnimGlance);
            advance_player_anim(g);
        } else {
            show_first_frame_of_script(g, script);
        }
    }
    p.current_anim_id = 0;
}

// The jump arc (Original: the body of UpdatePlayerStateJump, also the vehicle's hop).
void jump_body(Sim& g) {
    PlayerSlot& p = g.st.slots.player;
    PerLifeBlock& pl = g.st.per_life;
    pl.player_on_platform = 0;
    const u8 jump_frame = pl.jump_frame++;
    if (jump_frame < kJumpArcFrames) {
        i16 lift = tables::kJumpArcVelTable[jump_frame];
        if (pl.player_alt_mode_flag != 0) lift >>= 1;   // the vehicle hops lower (rounding down)
        p.vel_y = vel_y_of(p) + lift;
    } else {
        apply_player_gravity(g, kFallSpeed);
    }
    // quirk: an unsigned compare, so every leftward speed counts as fast and only slows down
    // (physics-and-collision.md 4)
    if (p.vel_x < kJumpSpeed) apply_player_acceleration(g, kJumpSpeed);
    else apply_player_friction(g);
    set_player_anim(g, kAnimJump, kAnimJump);
    advance_player_anim(g);
    apply_wind_drift(g);
    apply_wind_drift(g);
}

// Original: UpdatePlayerStateJump. State 2; refused (idle instead) while the jump cooldown runs.
void update_player_state_jump(Sim& g, u8 script) {
    if (g.st.per_life.attack_anim_lock != 0) {
        continue_attack_anim(g, script);
        return;
    }
    if (g.st.per_life.jump_cooldown != 0) {
        update_player_state_idle(g, script);
        return;
    }
    jump_body(g);
}

// Original: UpdatePlayerAltStateBounce. Vehicle state 2 (Up): after a long enough run-up the
// vehicle takes off, else it hops.
void update_player_vehicle_up(Sim& g) {
    PerLifeBlock& pl = g.st.per_life;
    PlayerSlot& p = g.st.slots.player;
    if (pl.stroke_counter < kVehicleTakeOffRunUp) {
        jump_body(g);
        return;
    }
    pl.player_air_flags = kFlying;
    pl.momentum_counter = kVehicleTakeOffLift;
    p.y = y_of(p) - 3;
    pl.stroke_counter = 0;
    apply_wind_drift(g);
    apply_wind_drift(g);
}

// Original: UpdatePlayerStateCharge. State 4 (crawl: Down with left or right); charges the club.
void update_player_state_charge(Sim& g, u8 script) {
    GameState& s = g.st;
    if (s.per_life.attack_anim_lock != 0) {
        continue_attack_anim(g, script);
        return;
    }
    s.per_life.player_action_ticks = 0;
    s.per_life.landing_block_timer = 4;
    increment_charge_level(g);
    const int speed = std::abs(vel_x_of(s.slots.player));
    if (speed > kCrawlSpeed) {
        update_player_state_idle(g, script);
        return;
    }
    apply_player_acceleration(g, kCrawlSpeed);
    // quirk: the animation key is the speed before the acceleration, not the state 4, so the
    // crawl script restarts while the speed changes (player.md 3)
    set_player_anim(g, static_cast<u8>(speed), script);
    advance_player_anim(g);
}

// Original: UpdatePlayerStateCrouch. State 5; vehicle states 0 and 3..7 (standing).
void update_player_state_crouch(Sim& g, u8 key, u8 script) {
    GameState& s = g.st;
    if (s.per_life.attack_anim_lock != 0) {
        continue_attack_anim(g, script);
        return;
    }
    s.per_life.stroke_counter = 0;
    s.per_life.landing_block_timer = 4;
    set_player_anim(g, key, script);
    advance_player_anim(g);
    apply_player_friction(g);
    increment_charge_level(g);
}

// Original: UpdatePlayerStateRun. State 1 (both modes); the vehicle counts its run-up at speed.
void update_player_state_run(Sim& g, u8 key, u8 script) {
    GameState& s = g.st;
    if (s.per_life.attack_anim_lock != 0) {
        continue_attack_anim(g, script);
        return;
    }
    // the 16-bit absolute value, compared signed: -32768 stays negative, as in the original
    const i16 speed = static_cast<i16>(std::abs(vel_x_of(s.slots.player)));
    if (speed >= kVehicleRunUpSpeed && s.per_life.player_alt_mode_flag != 0) {
        s.per_life.stroke_counter = sat_inc8(s.per_life.stroke_counter);
        if (s.per_life.stroke_counter == kRunUpTrailFrame) emit_player_trail(g);
    }
    s.per_life.player_action_ticks = sat_inc8(s.per_life.player_action_ticks);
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
    set_player_anim(g, lo8(g.st.slots.player.vel_x), script);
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
    case PlayerStateHandler::UpdatePlayerAltStateBounce: update_player_vehicle_up(g); return;
    case PlayerStateHandler::BareReturn:
        // quirk: the vehicle's hurt state has no handler (its table entry is a bare return):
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
    if (g.st.per_life.horizontal_input_held != 0) push = static_cast<i16>(p.facing * 16);
    // a shift by 16 or more leaves only the sign, as a shift by 15
    push >>= p.motion_shift > 15 ? 15 : p.motion_shift;
    const i16 speed = vel_x_of(p) + push;
    const i16 min_speed = -speed_limit;
    if (speed >= speed_limit) p.vel_x = speed_limit;
    else if (speed <= min_speed) p.vel_x = min_speed;
    else p.vel_x = speed;
}

// Original: ApplyWindDrift. The wind pushes left by snow_wind / 8 (never negative), and a
// leftward speed beyond kWindFloorSpeed is cut to it; there is no cap to the right.
void apply_wind_drift(Sim& g) {
    PlayerSlot& p = g.st.slots.player;
    p.vel_x -= g.st.per_life.snow_wind >> 3;
    if (vel_x_of(p) < kWindFloorSpeed) p.vel_x = static_cast<u16>(kWindFloorSpeed);
}

// Original: ApplyPlayerGravity. The fall speed grows by 16 up to fall_speed_limit (a faster fall
// is cut to it); a gliding vehicle: by 4, up to an eighth of the limit.
void apply_player_gravity(Sim& g, i16 fall_speed_limit) {
    PlayerSlot& p = g.st.slots.player;
    i16 gravity = 16;
    if (g.st.per_life.player_air_flags == kFlying) {
        gravity = 4;
        fall_speed_limit >>= 3;
    }
    const i16 speed = vel_y_of(p) + gravity;
    p.vel_y = speed < fall_speed_limit ? speed : fall_speed_limit;
}

// Original: ApplyPlayerFriction. The speed shrinks toward 0 by 12 >> motion_shift (the shift
// count taken modulo 32), keeping its sign.
void apply_player_friction(Sim& g) {
    PlayerSlot& p = g.st.slots.player;
    const bool leftward = vel_x_of(p) < 0;
    const int slowdown = 12 >> (p.motion_shift & 31u);
    int speed = std::abs(vel_x_of(p));
    speed = speed >= slowdown ? speed - slowdown : 0;
    p.vel_x = static_cast<u16>(leftward ? -speed : speed);
}

// Original: ApplyAirMotionAnim. Air control and gravity, then the airborne body frame: the
// vehicle shows rising or falling; on foot the falling frames show while falling (and arm the
// jump cooldown) unless an attack is in progress.
void apply_air_motion_anim(Sim& g) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    apply_player_acceleration(g, kAirSpeed);
    apply_player_gravity(g, kFallSpeed);
    u8 frame = 0;
    if (s.per_life.player_alt_mode_flag != 0) {
        frame = vel_y_of(p) >= 0 ? kFrameVehicleFalling : kFrameVehicleRising;
    } else {
        if (vel_y_of(p) <= 0) return;
        s.per_life.jump_cooldown = kJumpCooldown;
        if (s.per_life.attack_anim_lock != 0) return;
        frame = s.per_life.fall_counter >= 12 ? kFrameFallingLong : kFrameFalling;
    }
    p.frame = frame | facing_mirror(p);
}

// Original: SetPlayerAirborne.
void set_player_airborne(Sim& g) { g.st.per_life.airborne_flag |= 1; }

// Original: BlockPlayerHorizontal (a wall): this frame's X step is undone, even when the X update
// had refused it, and the player stops.
void block_player_horizontal(Sim& g) {
    PlayerSlot& p = g.st.slots.player;
    p.x = x_of(p) - pixel_step(vel_x_of(p));
    p.vel_x = 0;
}

// Original: IncrementChargeLevel.
void increment_charge_level(Sim& g) {
    u8& charge = g.st.per_life.charge_level;
    if (charge <= kChargeCap) charge += 2;
}

// ---- dust trail ----------------------------------------------------------------------------

// Original: MaybeEmitPlayerTrail. Dust on every fourth frame (of the sprite pass counter).
void maybe_emit_player_trail(Sim& g) {
    if ((g.st.per_life.sprite_pass_counter & 3) != 0) return;
    emit_player_trail(g);
}

// Original: EmitPlayerTrail.
void emit_player_trail(Sim& g) { emit_player_trail_at(g, g.st.slots.player.x, g.st.slots.player.y); }

// Original: EmitPlayerTrailAt. A dust record at the ring head; the head steps back one record,
// from the first to the last.
void emit_player_trail_at(Sim& g, u16 x, u16 y) {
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
    if (s.per_life.respawn_state != 0) return;
    if (s.game.lives == 0) {
        s.per_life.end_signal = 1;
        return;
    }
    --s.game.lives;
    s.life.energy = 0;
    s.per_life.respawn_state = 2;
}

// Original: FinishPlayerLanding.
void finish_player_landing(Sim& g) {
    PerLifeBlock& pl = g.st.per_life;
    pl.jump_cooldown = sat_dec8(pl.jump_cooldown);
    pl.jump_frame = 0;
    pl.airborne_flag = 2;
    pl.last_land_y = g.st.slots.player.y;
}

}  // namespace pre2
