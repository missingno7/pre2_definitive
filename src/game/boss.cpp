// The sprite boss of levels 2 and 8 (recon c/objects.c cs:70D7..75C3 and cs:80DE..824C;
// bosses.md 2, 5).
#include "game/boss.hpp"

#include "core/trap.hpp"
#include "game/boss_internal.hpp"
#include "game/effects.hpp"
#include "game/objects.hpp"
#include "game/sim.hpp"
#include "game/sound.hpp"
#include "game/tables/boss.hpp"

namespace pre2 {

namespace boss_detail {

void set_slot_frame(Sim& g, unsigned slot, u16 frame) {
    SlotHeader& h = g.st.slots.header(slot);
    const bool was_free = h.frame == kSlotFree;
    h.frame = frame;
    if (was_free != (frame == kSlotFree)) bump_slot_generation(g, slot);
}

// SetGaugeSprites (cs:7585). The image `mov ax, 8` is dead: the X of the first sprite is 0Dh.
void set_gauge_sprites(Sim& g, u16 count) {
    if (count >= kGaugeSlots) count = kGaugeSlots;
    unsigned i = 0;
    if (count != 0) {
        activate_resource_slot(g, 0x0D);
        u16 x = 0x0D;
        for (; i < count; ++i) {
            set_slot_frame(g, kSlotGauge0 + i, 0x0135);
            g.st.slots.gauge[i].x = x;
            g.st.slots.gauge[i].y = 0x00AA;
            x = w16(x + 5);
        }
    }
    for (; i < kGaugeSlots; ++i) set_slot_frame(g, kSlotGauge0 + i, kSlotFree);
}

// The four debris groups and the key of a defeat (loc_7491; also level 5 loc_7001).
void spawn_defeat_debris(Sim& g) {
    Scratch& sc = g.st.scratch;
    spawn_four_debris_particles(g);
    sc.effect_origin_x = w16(sc.effect_origin_x + 0x20);
    sc.effect_origin_y = w16(sc.effect_origin_y + 0x20);
    spawn_four_debris_particles(g);
    sc.effect_origin_x = w16(sc.effect_origin_x - 0x40);
    spawn_four_debris_particles(g);
    sc.effect_origin_x = w16(sc.effect_origin_x - 0x20);
    sc.effect_origin_y = w16(sc.effect_origin_y - 0x40);
    spawn_four_debris_particles(g);
    sc.effect_frame = 0x0063;
    spawn_effect_burst(g, 0, 0, 1);
}

}  // namespace boss_detail

namespace {

using boss_detail::set_slot_frame;
using boss_detail::spawn_defeat_debris;

// A Boss*PartSlot field as a render slot number. The image value (0000h) is never read in play
// (STATE_MAP open question 5).
unsigned boss_part_slot(u8 slot) {
    if (slot == kBossPartUnset) unreachable_quirk("Boss*PartSlot read before the first PlaceBossParts");
    return slot;
}

AudioSource slot_source(const Sim& g, AudioSourceKind kind, unsigned slot) {
    const SlotHeader& h = g.st.slots.header(slot);
    AudioSource src;
    src.kind = kind;
    src.x = s16(h.x);
    src.y = s16(h.y);
    src.slot = static_cast<u8>(slot);
    return src;
}

// IncrementBossCounter (cs:757A): BossCounter + 1, saturating at FFh.
void increment_boss_counter(Sim& g) { g.st.per_life.boss_counter = sat_inc8(g.st.per_life.boss_counter); }

// ApplyBossPartContact (cs:81F3): one live, drawn boss part overlapping the player.
void apply_boss_part_contact(Sim& g, unsigned slot) {
    const SlotHeader& part = g.st.slots.header(slot);
    if (part.frame == kSlotFree) return;
    if (!(part.flags() & kFlagsDrawn)) return;
    if (!test_hitbox_overlap(g, kSlotPlayer, slot)) return;
    const u8 penalty = b8(4 - g.st.live.boss.boss_level_factor);
    const u8 r = b8(g.st.per_life.boss_counter - penalty);
    g.st.per_life.boss_counter = (r & 0x80) ? 0 : r;
    drain_player_energy(g);
    start_sound_effect(g, 1, slot_source(g, AudioSourceKind::Boss, slot));
    PlayerSlot& pl = g.st.slots.player;
    pl.blink = 0x2C;                       // PlayerHurtTimer
    g.st.per_life.attack_anim_lock = 0;
    pl.vel_y = 0xFF80;
    pl.motion_shift = 3;
    u16 vx = 0x80;
    if (s16(pl.x) < s16(g.st.live.boss.boss_x)) vx = neg16(vx);
    pl.vel_x = vx;
    g.st.per_life.player_air_flags = 0;
}

// CheckPlayerBossContact (cs:81B4): P4 and P3 hurt, P2 is a bounce pad.
void check_player_boss_contact(Sim& g) {
    if (g.st.per_life.respawn_state != 0) return;
    apply_boss_part_contact(g, boss_part_slot(g.st.boss.boss_strike_part_slot));
    apply_boss_part_contact(g, boss_part_slot(g.st.boss.boss_guard_part_slot));
    const unsigned weak = boss_part_slot(g.st.boss.boss_weak_part_slot);
    if (!test_hitbox_overlap(g, kSlotPlayer, weak)) return;
    if (g.st.scratch.landing_flag == 0) return;
    u16 vy = 0xFFC0;
    if (g.st.input.input_up != 0) {
        vy = 0xFF80;
        start_sound_effect(g, 3, slot_source(g, AudioSourceKind::Boss, weak));
    }
    g.st.slots.player.vel_y = vy;
}

// CheckHazardHitsBoss (cs:8182): weapon slot `slot` against the guard part (frame 19Ch/19Dh:
// the weapon is freed without damage) and then the weak part. Returns the CF (true = hit).
bool check_hazard_hits_boss(Sim& g, unsigned slot) {
    if (g.st.slots.header(slot).frame == kSlotFree) return false;
    const unsigned guard = boss_part_slot(g.st.boss.boss_guard_part_slot);
    const u16 f = g.st.slots.header(guard).frame & kFrameNumberMask;
    if (f == 0x019D || f == 0x019C) {
        if (test_hitbox_overlap(g, slot, guard)) {
            set_slot_frame(g, slot, kSlotFree);
            return false;
        }
    }
    return test_hitbox_overlap(g, slot, boss_part_slot(g.st.boss.boss_weak_part_slot));
}

// BossHit (loc_80F7..loc_8181): damage from weapon slot `slot`.
void boss_hit(Sim& g, unsigned slot) {
    const u16 tick = g.st.per_life.sprite_pass_counter;
    if (abs16(w16(tick - g.st.boss.boss_hit_tick)) <= 0x16) return;
    g.st.boss.boss_hit_tick = tick;
    start_sound_effect(g, 8, slot_source(g, AudioSourceKind::Record, slot));
    for (BossPartSlot& p : g.st.slots.boss_parts) p.set_flags(p.flags() | kFlagsFlash);
    g.st.per_life.player_alt_mode_flag = 0;
    increment_boss_counter(g);
    assets::BossBlock& boss = g.st.live.boss;
    const u16 dmg = g.st.game.player_attack_power;
    const u16 e = w16(boss.boss_energy - dmg);
    boss.boss_energy = e;
    if (e & 0x8000) {
        // Defeat; the weapon is not freed and the timer is kept. Energy exactly 0 is no defeat.
        boss.boss_state = 6;
        g.st.per_life.boss_vel_y = 0xFF80;
        return;
    }
    if (dmg > 0x14) {
        u16 vx = 0x30;
        if (!(s16(boss.boss_x) >= s16(g.st.slots.player.x))) vx = neg16(vx);
        g.st.per_life.boss_vel_x = vx;
        u16 vy = 0xFFC0;
        if (s16(g.st.per_life.boss_vel_y) > 0) vy = w16(vy << 1);
        g.st.per_life.boss_vel_y = vy;
        boss.boss_state = 5;
    }
    g.st.boss.boss_state_timer = 0;
    set_slot_frame(g, slot, kSlotFree);
}

// CheckBossHits (cs:80DE): slot 0, then the thrown weapons 2..5; at most one hit.
void check_boss_hits(Sim& g) {
    if (check_hazard_hits_boss(g, kSlotAttack)) {
        boss_hit(g, kSlotAttack);
        return;
    }
    for (unsigned n = 0; n < kProjectileSlots; ++n) {
        const unsigned slot = kSlotProjectile0 + n;
        if (check_hazard_hits_boss(g, slot)) {
            boss_hit(g, slot);
            return;
        }
    }
}

// The state machine (loc_71AB..loc_74EA). Returns false on the defeat frame (state 6 exit:
// no animation op and no hit test).
bool run_boss_state(Sim& g) {
    assets::BossBlock& boss = g.st.live.boss;
    BossWorkspace& w = g.st.boss;
    PerLifeBlock& pl = g.st.per_life;
    const u16 player_x = g.st.slots.player.x;

    switch (boss.boss_state) {
    case 0:  // loc_71AB: dormant
        if (w.boss_dist_x < 0xFA) {
            w.boss_state_timer = 0;
            boss.boss_state = 1;
        } else {
            pl.boss_counter = 0;
            w.boss_anim_ptr = tables::kBossAnimDormant;
        }
        return true;

    case 1:  // loc_71E0: watch
        if (w.boss_dist_x >= 0xFA) {
            boss.boss_state = 0;
            return true;
        }
        w.boss_state_timer = w16(w.boss_state_timer + 1);
        if (boss.boss_energy < 0x3C) {
            boss.boss_state = 2;   // quirk: timer kept (bosses.md 2.4)
            return true;
        }
        w.boss_anim_ptr = tables::kBossAnimWatch;
        if (w.boss_state_timer >= 0x6E) {
            boss.boss_state = 2;
            increment_boss_counter(g);
            w.boss_state_timer = 0;
        } else if (pl.attack_anim_lock != 0 && (lo8(pl.sprite_pass_counter) & 7) == 0) {
            increment_boss_counter(g);
        } else if (pl.boss_counter >= 0x0A) {
            boss.boss_state = 3;
            w.boss_state_timer = 0;
        } else if (pl.boss_counter > 3) {
            boss.boss_state = 2;
            w.boss_state_timer = 0;
        }
        return true;

    case 2: {  // loc_726C: leap and aimed jump
        w.boss_state_timer = w16(w.boss_state_timer + 1);
        if (w.boss_state_timer == 0x2C) {
            check_player_boss_contact(g);
            pl.boss_vel_y = 0xFF20;
            if (boss.boss_energy < 0x28 && w.boss_dist_x < 0x50) {
                boss.boss_state = 4;
                w.boss_state_timer = 0;
            }
            w.boss_anim_ptr = tables::kBossAnimLeap;
            return true;
        }
        if (w.boss_state_timer < 0x2C) {
            check_player_boss_contact(g);
            if (w.boss_dist_x >= 0x4B) {
                w.boss_anim_ptr = tables::kBossAnimApproach;
            } else {
                boss.boss_state = 3;
                w.boss_state_timer = 0;
            }
            return true;
        }
        // loc_72C4: timer above 2Ch
        if (s16(pl.boss_vel_y) > 0)
            w.boss_anim_ptr = s16(boss.boss_energy) >= 0x64 ? tables::kBossAnimFallStrong : tables::kBossAnimFallWeak;
        if (w.boss_dist_x <= 0x50) {
            w.boss_state_timer = 0;
            boss.boss_state = 3;
            pl.boss_counter = 0x0B;
            return true;
        }
        if (w.boss_state_timer < 0x58) return true;
        if (w.boss_state_timer != 0x58) {
            if (pl.boss_vel_y == 0) {
                pl.boss_counter = 3;
                w.boss_state_timer = 0;
                boss.boss_state = 1;
            }
            return true;
        }
        // loc_72FF: the aimed jump
        const u16 reach = w16(boss.boss_level_factor * 0x50);   // 8-bit mul
        w.boss_anim_ptr = tables::kBossAnimLeap;
        const u16 diff = w16(boss.boss_x - player_x);
        const u16 a = abs16(diff);
        u16 vx;
        u16 vy;
        if (a > reach) {
            vy = 0xFFA0;
            vx = 0x30;
        } else {
            const u16 q = static_cast<u16>(a / 14);   // 8-bit div
            if (q > 0xFF) unreachable_quirk("UpdateBossFight: aimed-jump divide overflow (INT 0)");
            const u16 v = w16(q << 4);
            vx = static_cast<u16>(v >> 1);
            vy = neg16(v);
        }
        pl.boss_vel_y = vy;
        if (!(s16(diff) < 0)) vx = neg16(vx);
        pl.boss_vel_x = vx;
        return true;
    }

    case 3: {  // loc_7370: attack
        check_player_boss_contact(g);
        w.boss_state_timer = w16(w.boss_state_timer + 1);
        u16 lim = 0x42;
        const u16 t = abs16(w16(boss.boss_energy - 0x32));
        if (t <= 0x19) lim = 0x9A;
        if (w.boss_state_timer > lim) {
            w.boss_state_timer = 0;
            boss.boss_state = 2;
            return true;
        }
        if (pl.boss_vel_y == 0) {
            const u16 d = w.boss_dist_x;
            if (d >= 0x64) {  // loc_73F1: hop toward the player
                pl.boss_vel_y = 0xFFAF;
                u16 vx = 0x50;
                if (!(s16(player_x) > s16(boss.boss_x))) vx = neg16(vx);
                pl.boss_vel_x = vx;
                return true;
            }
            if (d <= 0x19) {
                w.boss_anim_ptr = tables::kBossAnimAttackClose;
                return true;
            }
            if (d <= 0x23) {
                boss.boss_state = 4;
                w.boss_state_timer = 0;
                return true;
            }
            if (pl.boss_counter == 0) {
                boss.boss_state = 7;
                w.boss_state_timer = 0;
            }
            w.boss_anim_ptr = tables::kBossAnimAttackMid;
            return true;
        }
        w.boss_anim_ptr = s16(pl.boss_vel_y) > 0 ? tables::kBossAnimAttackFall : tables::kBossAnimLeap;
        return true;
    }

    case 4:  // loc_741A: pound
        check_player_boss_contact(g);
        w.boss_state_timer = w16(w.boss_state_timer + 1);
        if (w.boss_state_timer > 0x42) {
            boss.boss_state = 3;
            w.boss_state_timer = 0;
            return true;
        }
        w.boss_anim_ptr = tables::kBossAnimPound;
        if (pl.boss_vel_y == 0) pl.shake_magnitude = 4;
        return true;

    case 5:  // loc_7452: hit stagger
        w.boss_state_timer = w16(w.boss_state_timer + 1);
        if (w.boss_state_timer > 0x13) {
            w.boss_state_timer = 0;
            boss.boss_state = 1;
            return true;
        }
        w.boss_anim_ptr = tables::kBossAnimStagger;
        return true;

    case 6: {  // loc_747A: the defeat
        w.boss_anim_ptr = tables::kBossAnimDefeatRise;
        if (s16(pl.boss_vel_y) < 0) return true;
        boss.boss_state = assets::kBossInactive;
        for (unsigned n = 0; n < kBossPartSlots; ++n) set_slot_frame(g, kSlotBossPart0 + n, kSlotFree);
        g.st.scratch.effect_origin_x = g.st.slots.boss_parts[0].x;
        g.st.scratch.effect_origin_y = g.st.slots.boss_parts[0].y;
        spawn_defeat_debris(g);
        return false;
    }

    case 7:  // loc_74EA: retreat
        w.boss_state_timer = w16(w.boss_state_timer + 1);
        if (w.boss_state_timer > 0x2C) {
            boss.boss_state = 1;   // timer not reset
            return true;
        }
        w.boss_anim_ptr = tables::kBossAnimLeap;
        if (pl.boss_vel_y == 0) {
            pl.boss_vel_y = 0xFF9F;
            u16 vx = 0xFFD0;
            if (!(s16(player_x) > s16(boss.boss_x))) vx = neg16(vx);
            pl.boss_vel_x = vx;
            return true;
        }
        if (s16(pl.boss_vel_y) >= 0) w.boss_anim_ptr = tables::kBossAnimFallStrong;
        return true;

    default:
        return true;
    }
}

u8 boss_anim_byte(BossAnimRef r) {
    if (r.index >= tables::kBossAnimScripts.size()) unreachable_quirk("BossAnimCursor outside BossAnimScripts");
    return tables::kBossAnimScripts[r.index];
}

}  // namespace

// UpdateBossFight (cs:70D7).
void update_boss_fight(Sim& g) {
    assets::BossBlock& boss = g.st.live.boss;
    BossWorkspace& w = g.st.boss;
    PerLifeBlock& pl = g.st.per_life;

    // Gauge.
    u16 cx = static_cast<u16>(boss.boss_energy >> 3);
    const u16 f103 = g.st.slots.boss_parts[0].frame;
    if (f103 == kSlotFree || boss.boss_state == 6 || !(f103 & kFrameDrawn)) cx = 0;
    boss_detail::set_gauge_sprites(g, cx);

    // X motion inside BossMinX..BossMaxX (signed), never negative.
    const u16 ax = w16(sar16(pl.boss_vel_x, 4) + boss.boss_x);
    if (!(s16(ax) < 0) && !(s16(boss.boss_min_x) > s16(ax)) && !(s16(boss.boss_max_x) < s16(ax))) boss.boss_x = ax;

    // Y motion, ground probe, gravity. (The probe leaves the original's ES = LevelSegment; this
    // module never reads through ES: recon c/objects.c:1201.)
    boss.boss_y = w16(boss.boss_y + sar16(pl.boss_vel_y, 4));
    bool grounded = false;
    if (!(s16(pl.boss_vel_y) < 0)) {
        const u16 cell = make16(lo8(sar16(boss.boss_x, 4)), lo8(sar16(boss.boss_y, 4)));
        grounded = g.st.level.tables.ground_type_table[g.st.level.map[cell]] != 0;
    }
    if (grounded) {
        boss.boss_y = with_lo8(boss.boss_y, static_cast<u8>(lo8(boss.boss_y) & 0xF0));
        if (pl.boss_vel_y != 0) pl.shake_magnitude = 7;
        pl.boss_vel_y = 0;
        pl.boss_vel_x = 0;
    } else if (!(s16(pl.boss_vel_y) >= s16(0x00E0))) {
        pl.boss_vel_y = w16(pl.boss_vel_y + 0x10);
    }

    // loc_7172
    const u16 player_x = g.st.slots.player.x;
    w.boss_mirrored = boss.boss_x < player_x ? 1 : 0;
    const u16 dist = abs16(w16(player_x - boss.boss_x));
    w.boss_dist_x = dist;
    if (dist > 0x190) return;
    if (abs16(w16(g.st.slots.player.y - boss.boss_y)) > 0xFA) return;

    if (!run_boss_state(g)) return;

    // loc_7534: the animation op.
    const BossAnimRef anim = w.boss_anim_ptr;
    if (pl.boss_anim_latch != anim) {
        pl.boss_anim_latch = anim;
        w.boss_anim_cursor = anim;
    }
    u8 b = boss_anim_byte(w.boss_anim_cursor);
    while (b & 0x80) {
        w.boss_anim_cursor.index = w16(w.boss_anim_cursor.index + sx8(b));
        b = boss_anim_byte(w.boss_anim_cursor);
    }
    w.boss_op_byte = b;
    const u8 op = static_cast<u8>(b & 0xBF);
    w.boss_anim_cursor.index = w16(w.boss_anim_cursor.index + 1);
    w.boss_pose[0].x = boss.boss_x;
    w.boss_pose[0].y = boss.boss_y;
    boss_detail::place_boss_parts(g, op);
    check_boss_hits(g);
}

}  // namespace pre2
