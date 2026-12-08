// Player state handlers (StateHandlers / AltStateHandlers targets except the attack), the motion
// helpers, the dust trail and the respawn request (recon c/player.c; MODULE3; player.md 2-3, 5.3,
// 7; physics-and-collision.md 3-4).
#include "core/trap.hpp"
#include "game/player.hpp"
#include "game/player_internal.hpp"
#include "game/present.hpp"

namespace pre2 {

namespace {

using tables::PlayerStateHandler;

void update_player_state_idle(Sim& g, u8 seq);

// ContinueAttackAnim (MODULE3): with the attack lock set the other states run the attack body
// with AL = CurrentAnimId (the running attack script continues).
void continue_attack_anim(Sim& g, u8 seq) {
    update_player_state_attack(g, g.st.slots.player.current_anim_id, seq);
}

// UpdatePlayerStateIdle (MODULE3): state 0; also entered from the jump refusal (seq 2) and the
// crawl overspeed (seq 4) with their dispatch index.
void update_player_state_idle(Sim& g, u8 seq) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    if (s.per_life.attack_anim_lock != 0) {
        continue_attack_anim(g, seq);
        return;
    }
    s.per_life.stroke_counter = 0;
    apply_wind_drift(g);
    apply_player_friction(g);
    if (s.per_life.player_on_platform == 0 && p.vel_y != 0) {
        if (s.per_life.jump_frame > 4) apply_wind_drift(g);
        return;                                   // loc_5E0D: CurrentAnimId kept
    }
    const u16 ax = abs16(p.vel_x);
    if (ax >= 8) {
        // bit 7 of the frame high byte (body mirror) against bit 7 of PlayerVelXHigh
        const u8 fb = static_cast<u8>((p.flags() >> 7) & 1);
        const u8 vb = static_cast<u8>((p.vel_x_high() >> 7) & 1);
        if (fb == vb) {
            set_player_anim_locked(g, 0x12, 0x12);   // skid
            advance_player_anim(g);
            maybe_emit_player_trail(g);
        } else {
            idle_anim_from_dispatch(g, seq);
        }
        p.current_anim_id = 0;
        return;
    }
    if (ax != 0) {
        idle_anim_from_dispatch(g, seq);
        p.current_anim_id = 0;
        return;
    }
    // |PlayerVelX| == 0
    const InputState& in = s.input;
    bool table_search = false;
    if (s.per_life.player_action_ticks >= 0x1E) {
        if (in.input_look == 0 && (in.input_right & in.input_left) == 0) {
            s.per_life.player_action_ticks = static_cast<u8>(s.per_life.player_action_ticks - 3);
            set_player_anim_locked(g, 0x10, 0x10);   // out of breath
            advance_player_anim(g);
            p.current_anim_id = 0;
            return;
        }
    } else if ((in.input_right & in.input_left) == 0 && in.input_look == 0) {
        table_search = true;
    }
    if (!table_search) {
        // loc_5D83: look-around (13h), not on a platform
        if (s.per_life.player_on_platform != 0) {
            table_search = true;
        } else {
            set_player_anim_locked(g, 0x13, 0x13);
            advance_player_anim(g);
            if ((s.live.header.level_flags & 2) == 0 && s.per_life.scroll_follow_gate == 0) {
                if (s.view.modern.active) {
                    // The modern camera (project's own rule): the look-around is asked of its
                    // controller, in the direction faced; the camera step pans.
                    s.view.modern.look = (p.flags() & 0x80) == 0 ? i8{1} : i8{-1};
                } else {
                    // c/player.c idle look: the view geometry's idle_look_left / right (2 / 11h,
                    // measured on the original window centred in a wider view).
                    const u16 d = w16(sar16(p.x, 4) - s.camera.camera_col);
                    if ((p.flags() & 0x80) == 0) {
                        if (d > s.view.geo.idle_look_left) scroll_view_right(g);
                    } else {
                        if (d < s.view.geo.idle_look_right) scroll_view_left(g);
                    }
                }
            }
            p.current_anim_id = 0;
            return;
        }
    }
    // The idle table by wall time (SlowTickCount & 1FFh). quirk: the search runs on into
    // ProjectileKindHandlers, whose first word is above every key (tables::kIdleGlanceWindows).
    const u16 key = s.clocks.slow_tick_count & 0x1FF;
    for (const tables::IdleGlanceWindow& w : tables::kIdleGlanceWindows) {
        if (key < w.start) break;                    // loc_5DED: standing frame
        if (key < w.end) {                           // loc_5DE0: glance
            set_player_anim_locked(g, 0x11, 0x11);
            advance_player_anim(g);
            p.current_anim_id = 0;
            return;
        }
    }
    idle_anim_from_dispatch(g, seq);
    p.current_anim_id = 0;
}

// JumpBody (UpdatePlayerStateJump loc_5F41, also the alt bounce fall-through): the jump arc.
void jump_body(Sim& g) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    s.per_life.player_on_platform = 0;
    const u8 bl = s.per_life.jump_frame;
    s.per_life.jump_frame = static_cast<u8>(bl + 1);
    if (bl < 9) {
        i16 v = tables::kJumpArcVelTable[bl];
        if (s.per_life.player_alt_mode_flag != 0) v = static_cast<i16>(v >> 1);
        p.vel_y = w16(p.vel_y + v);
    } else {
        apply_player_gravity(g, 0xC0);
    }
    if (p.vel_x < 0x30) apply_player_acceleration(g, 0x30);   // unsigned compare (as the original)
    else apply_player_friction(g);
    set_player_anim(g, 2, 2);
    advance_player_anim(g);
    apply_wind_drift(g);
    apply_wind_drift(g);
}

// UpdatePlayerStateJump (MODULE3): state 2.
void update_player_state_jump(Sim& g, u8 seq) {
    if (g.st.per_life.attack_anim_lock != 0) {
        continue_attack_anim(g, seq);
        return;
    }
    if (g.st.per_life.jump_cooldown != 0) {
        update_player_state_idle(g, seq);
        return;
    }
    jump_body(g);
}

// UpdatePlayerAltStateBounce (MODULE3): alt-mode state 2: take-off once StrokeCounter reached
// 18h, else the jump body.
void update_player_alt_state_bounce(Sim& g) {
    PerLifeBlock& pl = g.st.per_life;
    if (pl.stroke_counter < 0x18) {
        jump_body(g);
        return;
    }
    pl.player_air_flags = 1;
    pl.momentum_counter = 0x18;
    g.st.slots.player.y = w16(g.st.slots.player.y - 3);
    pl.stroke_counter = 0;
    apply_wind_drift(g);
    apply_wind_drift(g);
}

// UpdatePlayerStateCharge (MODULE3): state 4 (crawl).
void update_player_state_charge(Sim& g, u8 seq) {
    GameState& s = g.st;
    if (s.per_life.attack_anim_lock != 0) {
        continue_attack_anim(g, seq);
        return;
    }
    s.per_life.player_action_ticks = 0;
    s.per_life.landing_block_timer = 4;
    increment_charge_level(g);
    const u16 ax = abs16(s.slots.player.vel_x);
    if (ax > 0x20) {
        update_player_state_idle(g, seq);
        return;
    }
    apply_player_acceleration(g, 0x20);
    // quirk: the key is the low byte of |PlayerVelX| before the acceleration (the compare left
    // AX holding the speed), not the state 4 (player.md 3)
    set_player_anim(g, lo8(ax), seq);
    advance_player_anim(g);
}

// UpdatePlayerStateCrouch (MODULE3): state 5; alt-mode states 0, 3..7.
void update_player_state_crouch(Sim& g, u8 al, u8 seq) {
    GameState& s = g.st;
    if (s.per_life.attack_anim_lock != 0) {
        continue_attack_anim(g, seq);
        return;
    }
    s.per_life.stroke_counter = 0;
    s.per_life.landing_block_timer = 4;
    set_player_anim(g, al, seq);
    advance_player_anim(g);
    apply_player_friction(g);
    increment_charge_level(g);
}

// UpdatePlayerStateRun (MODULE3): state 1 (both modes).
void update_player_state_run(Sim& g, u8 al, u8 seq) {
    GameState& s = g.st;
    if (s.per_life.attack_anim_lock != 0) {
        continue_attack_anim(g, seq);
        return;
    }
    const u16 ax = abs16(s.slots.player.vel_x);
    if (s16(ax) >= 0x40 && s.per_life.player_alt_mode_flag != 0) {
        s.per_life.stroke_counter = sat_inc8(s.per_life.stroke_counter);
        if (s.per_life.stroke_counter == 0x17) emit_player_trail(g);
    }
    s.per_life.player_action_ticks = sat_inc8(s.per_life.player_action_ticks);
    apply_player_acceleration(g, 0x50);
    apply_wind_drift(g);
    set_player_anim(g, al, seq);
    advance_player_anim(g);
}

// UpdatePlayerStateHurt (MODULE3): state 8 (normal mode). No attack-lock check.
void update_player_state_hurt(Sim& g, u8 seq) {
    apply_wind_drift(g);
    apply_player_friction(g);
    // quirk: ApplyPlayerFriction leaves AX = the new PlayerVelX, so the key is its low byte,
    // not the state 8 (player.md 3)
    set_player_anim(g, lo8(g.st.slots.player.vel_x), seq);
    advance_player_anim(g);
}

}  // namespace

// The `call word ptr [bx+StateHandlers]` of UpdatePlayer.
void dispatch_player_state(Sim& g, PlayerStateHandler handler, u8 al, u8 seq) {
    switch (handler) {
    case PlayerStateHandler::UpdatePlayerStateIdle: update_player_state_idle(g, seq); return;
    case PlayerStateHandler::UpdatePlayerStateRun: update_player_state_run(g, al, seq); return;
    case PlayerStateHandler::UpdatePlayerStateJump: update_player_state_jump(g, seq); return;
    case PlayerStateHandler::UpdatePlayerStateAttack: update_player_state_attack(g, al, seq); return;
    case PlayerStateHandler::UpdatePlayerStateCharge: update_player_state_charge(g, seq); return;
    case PlayerStateHandler::UpdatePlayerStateCrouch: update_player_state_crouch(g, al, seq); return;
    case PlayerStateHandler::UpdatePlayerStateHurt: update_player_state_hurt(g, seq); return;
    case PlayerStateHandler::UpdatePlayerAltStateBounce: update_player_alt_state_bounce(g); return;
    case PlayerStateHandler::BareReturn:
        // quirk: AltStateHandlers[8] is the text 'LE' (454Ch), the `ret` at the end of
        // SetLatchCopyMode: the alt-mode hurt state does nothing (player.md 2)
        return;
    }
}

// ---- motion helpers ------------------------------------------------------------------------

// ApplyPlayerAcceleration (MODULE3): PlayerVelX += (facing * 16) sar MotionShift while a
// horizontal input is held, clamped to +-bp (the high side stores the bound).
void apply_player_acceleration(Sim& g, u16 bp) {
    const GameState& s = g.st;
    PlayerSlot& p = g.st.slots.player;
    u16 ax = 0;
    if (s.per_life.horizontal_input_held != 0) ax = w16(p.facing << 4);
    unsigned sh = p.motion_shift;
    if (sh > 15) sh = 15;   // a 16-bit sar by 16..31 gives the sign as a sar by 15
    ax = sar16(ax, sh);
    const u16 dx = w16(p.vel_x + ax);
    u16 out = bp;
    if (s16(dx) < s16(bp)) {
        const u16 nb = neg16(bp);
        out = (s16(dx) <= s16(nb)) ? nb : dx;
    }
    p.vel_x = out;
}

// ApplyWindDrift (MODULE3): PlayerVelX -= SnowWind >> 3 (unsigned); floored at -60h, the top is
// never clamped.
void apply_wind_drift(Sim& g) {
    PlayerSlot& p = g.st.slots.player;
    p.vel_x = w16(p.vel_x - (g.st.per_life.snow_wind >> 3));
    if (s16(p.vel_x) < -0x60) p.vel_x = 0xFFA0;
}

// ApplyPlayerGravity (MODULE3): PlayerVelY = min(PlayerVelY + 10h, bp) (signed); with
// PlayerAirFlags == 1 the step is 4 and the cap bp sar 3.
void apply_player_gravity(Sim& g, u16 bp) {
    PlayerSlot& p = g.st.slots.player;
    u16 ax = 0x10;
    if (g.st.per_life.player_air_flags == 1) {
        ax = 4;
        bp = sar16(bp, 3);
    }
    const u16 dx = w16(p.vel_y + ax);
    if (s16(dx) < s16(bp)) bp = dx;
    p.vel_y = bp;
}

// ApplyPlayerFriction (MODULE3 cs:6333).
void apply_player_friction(Sim& g) {
    PlayerSlot& p = g.st.slots.player;
    bool negative = false;
    u16 ax = p.vel_x;
    if (s16(ax) < 0) {
        ax = neg16(ax);
        negative = true;
    }
    const unsigned cl = p.motion_shift & 0x1Fu;   // the 386 shift count is masked to 5 bits
    const u16 dx = (cl >= 16) ? 0 : static_cast<u16>(0x0C >> cl);
    ax = (ax >= dx) ? w16(ax - dx) : 0;
    if (negative) ax = neg16(ax);
    p.vel_x = ax;
}

// ApplyAirMotionAnim (MODULE3): air control 50h, gravity cap C0h, then the air frame (alt: 2Dh
// rising / 2Eh; normal: 0Ch / 0Dh while falling and not attacking, JumpCooldown = 6).
void apply_air_motion_anim(Sim& g) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    apply_player_acceleration(g, 0x50);
    apply_player_gravity(g, 0xC0);
    u8 al = 0;
    if (s.per_life.player_alt_mode_flag != 0) {
        al = (s16(p.vel_y) >= 0) ? 0x2E : 0x2D;
    } else {
        if (s16(p.vel_y) <= 0) return;
        s.per_life.jump_cooldown = 6;
        if (s.per_life.attack_anim_lock != 0) return;
        al = (s.per_life.fall_counter >= 0x0C) ? 0x0D : 0x0C;
    }
    p.frame = make16(al, static_cast<u8>(lo8(p.facing) & 0x80));
}

// SetPlayerAirborne (MODULE3): AirborneFlag |= 1.
void set_player_airborne(Sim& g) { g.st.per_life.airborne_flag |= 1; }

// BlockPlayerHorizontal (MODULE3): undo this frame's X step and stop.
void block_player_horizontal(Sim& g) {
    PlayerSlot& p = g.st.slots.player;
    p.x = w16(p.x - sar16(p.vel_x, 4));
    p.vel_x = 0;
}

// IncrementChargeLevel (MODULE3): ChargeLevel += 2 while <= 30h.
void increment_charge_level(Sim& g) {
    u8& c = g.st.per_life.charge_level;
    if (c <= 0x30) c = static_cast<u8>(c + 2);
}

// ---- dust trail ----------------------------------------------------------------------------

// MaybeEmitPlayerTrail (MODULE3): a trail record every fourth frame.
void maybe_emit_player_trail(Sim& g) {
    if ((lo8(g.st.per_life.sprite_pass_counter) & 3) != 0) return;
    emit_player_trail(g);
}

// EmitPlayerTrail (MODULE3): a trail record at the player.
void emit_player_trail(Sim& g) { emit_player_trail_at(g, g.st.slots.player.x, g.st.slots.player.y); }

// EmitPlayerTrailAt (MODULE3 cs:5E41): record (x, y, frame 35h) at PopupRingHead; the head steps
// back one slot (trail 0 wraps to trail 4, 4F76h -> 4FBEh).
void emit_player_trail_at(Sim& g, u16 x, u16 y) {
    u8& head = g.st.life.popup_ring_head;
    if (head >= kTrailSlots) unreachable_quirk("PopupRingHead outside the trail ring");
    TrailSlot& t = g.st.slots.trail[head];
    t.x = x;
    t.y = y;
    t.frame = 0x0035;
    bump_slot_generation(g, kSlotTrail0 + head);   // a ring record handed out (scene.hpp (a))
    head = (head == 0) ? static_cast<u8>(kTrailSlots - 1) : static_cast<u8>(head - 1);
}

// ---- respawn and landing tail --------------------------------------------------------------

// TriggerPlayerRespawn (MODULE3): the respawn request.
void trigger_player_respawn(Sim& g) { trigger_player_respawn_core(g); }

// TriggerPlayerRespawnCore (MODULE3 cs:65B3).
void trigger_player_respawn_core(Sim& g) {
    GameState& s = g.st;
    if (s.per_life.respawn_state != 0) return;
    if (s.game.lives == 0) {
        s.per_life.end_signal = 1;
        return;
    }
    s.game.lives = static_cast<u8>(s.game.lives - 1);
    s.life.energy = 0;
    s.per_life.respawn_state = 2;
}

// FinishPlayerLanding (MODULE3 cs:64DF).
void finish_player_landing(Sim& g) {
    PerLifeBlock& pl = g.st.per_life;
    pl.jump_cooldown = sat_dec8(pl.jump_cooldown);
    pl.jump_frame = 0;
    pl.airborne_flag = 2;
    pl.last_land_y = g.st.slots.player.y;
}

}  // namespace pre2
