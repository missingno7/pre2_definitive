// The gorilla: the sprite boss of levels 2 and 8 (bosses.md 2, 5; recon c/objects.c
// UpdateBossFight and its helpers).
//
// The gorilla is five sprites on a skeleton (boss_pose.cpp) around an anchor that moves with a
// velocity and gravity of its own. A state machine picks what it does each frame (watch, leap,
// attack, pound, ...) and which animation script runs; the script picks the pose. The player can
// hurt it only by hitting its weak part; its strike and guard parts hurt the player, and the weak
// part is a bounce pad when landed on.
#include "game/boss.hpp"

#include <algorithm>
#include <cstdlib>

#include "core/trap.hpp"
#include "game/boss_internal.hpp"
#include "game/effects.hpp"
#include "game/objects.hpp"
#include "game/sim.hpp"
#include "game/sound.hpp"
#include "game/tables/boss.hpp"

namespace pre2 {

namespace boss_detail {

namespace {

// The gauge: one sprite per 8 energy points, left to right along the bottom of the screen.
constexpr u16 kGaugeFrame = 0x0135;
constexpr int kGaugeLeftX = 13;   // (cyxx/blues draws from 8: the original loads 8, then 13 over it)
constexpr int kGaugeSpacing = 5;
constexpr u16 kGaugeY = 170;
constexpr u8 kBossMusicSlot = 0x0D;   // resource slot of MONSTER.TRK

constexpr u16 kKeyFrame = 0x0063;     // the key that opens the exit (blues: the lighter)

}  // namespace

void set_slot_frame(Sim& g, unsigned slot, u16 frame) {
    SlotHeader& h = g.st.slots.header(slot);
    const bool was_free = h.is_free();
    h.frame = frame;
    if (was_free != (frame == kSlotFree)) bump_slot_generation(g, slot);
}

void knock_back_player(Sim& g, int vel_x, int vel_y) {
    PlayerSlot& player = g.st.slots.player;
    player.blink = kHurtFrames;
    g.st.per_life.attack_anim_lock = 0;
    player.vel_y = static_cast<u16>(vel_y);
    player.motion_shift = kKnockbackTraction;
    player.vel_x = static_cast<u16>(vel_x);
}

void set_gauge_sprites(Sim& g, unsigned count) {
    count = std::min(count, kGaugeSlots);
    if (count != 0) activate_resource_slot(g, kBossMusicSlot);
    for (unsigned i = 0; i < kGaugeSlots; ++i) {
        if (i >= count) {
            set_slot_frame(g, kSlotGauge0 + i, kSlotFree);
            continue;
        }
        set_slot_frame(g, kSlotGauge0 + i, kGaugeFrame);
        g.st.slots.gauge[i].x = static_cast<u16>(kGaugeLeftX + kGaugeSpacing * static_cast<int>(i));
        g.st.slots.gauge[i].y = kGaugeY;
    }
}

void spawn_defeat_debris(Sim& g) {
    struct Offset {
        int x, y;
    };
    constexpr Offset kFans[] = {{0, 0}, {32, 32}, {-32, 32}, {-64, -32}};
    Scratch& sc = g.st.scratch;
    const u16 origin_x = sc.effect_origin_x;
    const u16 origin_y = sc.effect_origin_y;
    for (const Offset& o : kFans) {
        sc.effect_origin_x = static_cast<u16>(origin_x + o.x);
        sc.effect_origin_y = static_cast<u16>(origin_y + o.y);
        spawn_four_debris_particles(g);
    }
    sc.effect_frame = kKeyFrame;
    spawn_effect_burst(g, 0, 0, 1);
}

}  // namespace boss_detail

namespace {

using boss_detail::kAnimJump;
using boss_detail::kBounceVelY;
using boss_detail::kHighBounceVelY;
using boss_detail::set_slot_frame;

// BossState: what the gorilla is doing (bosses.md 2.4). assets::kBossInactive: no gorilla, or
// defeated.
enum GorillaState : u8 {
    kDormant = 0,      // the player is far away
    kWatching = 1,     // facing the player, growing restless
    kLeaping = 2,      // the approach, the straight leap and the jump aimed at the player
    kAttacking = 3,    // close combat: hops toward the player, swings, pounds or retreats
    kPounding = 4,     // pounds the ground, shaking the screen
    kStaggered = 5,    // knocked back by a heavy hit
    kDefeated = 6,     // rising after the killing hit; the debris and the key at the top
    kRetreating = 7,   // jumps away from the player
};

// The gorilla acts only while the player is this close (both axes, in pixels); outside, it only
// moves and shows its gauge.
constexpr int kActiveRangeX = 400;
constexpr int kActiveRangeY = 250;

constexpr int kWakeDistance = 250;          // dormant <-> watching
constexpr u16 kWatchFrames = 110;           // watching this long ends in a leap
constexpr u16 kLeapTakeoffFrame = 44;       // the leap: the approach before it, the fall after
constexpr u16 kAimedJumpFrame = 88;
constexpr u16 kPoundFrames = 66;
constexpr u16 kStaggerFrames = 19;
constexpr u16 kRetreatFrames = 44;

// Speeds, 1/16 px per frame (y: negative is up).
constexpr int kGravity = 16;
constexpr int kTerminalFallVelY = 224;
constexpr int kLeapVelY = -224;

// Frames of the guard part with the guard raised: a weapon striking it is destroyed.
constexpr u16 kGuardRaisedFrameA = 0x019C;
constexpr u16 kGuardRaisedFrameB = 0x019D;

// Hits closer together than this (in frames) count once.
constexpr int kHitCooldownFrames = 22;
// A hit of more attack power than this staggers the gorilla.
constexpr int kStaggeringDamage = 20;

// A part slot remembered by the last pose (PlaceBossParts), as a render slot number. The value
// the original starts with is never read in play (STATE_MAP open question 5).
unsigned boss_part_slot(u8 slot) {
    if (slot == kBossPartUnset) unreachable_quirk("Boss*PartSlot read before the first PlaceBossParts");
    return slot;
}

AudioSource slot_source(const Sim& g, AudioSourceKind kind, unsigned slot) {
    const SlotHeader& h = g.st.slots.header(slot);
    AudioSource src;
    src.kind = kind;
    src.x = static_cast<i16>(h.x);
    src.y = static_cast<i16>(h.y);
    src.slot = static_cast<u8>(slot);
    return src;
}

// The gorilla's aggression (BossCounter) grows by one, up to 255 (Original: IncrementBossCounter).
void increment_aggression(Sim& g) { g.st.per_life.boss_counter = sat_inc8(g.st.per_life.boss_counter); }

// A strike or guard part that was drawn last frame and overlaps the player hurts him: one energy
// step, a knock-back away from the gorilla, and the gorilla calms down by 4 - BossLevelFactor
// (Original: ApplyBossPartContact). There is no hurt-countdown test: the part drains every frame
// it overlaps.
void part_hurts_player(Sim& g, unsigned slot) {
    const SlotHeader& part = g.st.slots.header(slot);
    if (part.is_free() || !(part.flags() & kFlagsDrawn) || !test_hitbox_overlap(g, kSlotPlayer, slot)) return;
    const assets::BossBlock& boss = g.st.live.boss;
    // The aggression counter is a byte: a result with its sign bit set (below 0, or a counter
    // that was above 127) becomes 0.
    const u8 calm_down = static_cast<u8>(4 - boss.boss_level_factor);
    const u8 aggression = static_cast<u8>(g.st.per_life.boss_counter - calm_down);
    g.st.per_life.boss_counter = aggression >= 0x80 ? 0 : aggression;
    drain_player_energy(g);
    start_sound_effect(g, boss_detail::kSoundPlayerHurt, slot_source(g, AudioSourceKind::Boss, slot));
    const i16 player_x = g.st.slots.player.x;
    const i16 boss_x = boss.boss_x;
    boss_detail::knock_back_player(g, player_x < boss_x ? -128 : 128, -128);
    g.st.per_life.player_air_flags = 0;
}

// The gorilla's touch (Original: CheckPlayerBossContact), with the part slots of the previous
// frame's pose: the strike and guard parts hurt the player; landing on the weak part bounces him,
// higher and with a sound while up is held.
void check_player_contact(Sim& g) {
    if (g.st.per_life.respawn_state != 0) return;
    part_hurts_player(g, boss_part_slot(g.st.boss.boss_strike_part_slot));
    part_hurts_player(g, boss_part_slot(g.st.boss.boss_guard_part_slot));
    const unsigned weak = boss_part_slot(g.st.boss.boss_weak_part_slot);
    if (!test_hitbox_overlap(g, kSlotPlayer, weak)) return;
    if (g.st.scratch.landing_flag == 0) return;
    int bounce = kBounceVelY;
    if (g.st.input.input_up != 0) {
        bounce = kHighBounceVelY;
        start_sound_effect(g, boss_detail::kSoundHighBounce, slot_source(g, AudioSourceKind::Boss, weak));
    }
    g.st.slots.player.vel_y = static_cast<u16>(bounce);
}

// Whether the live weapon in `slot` hits the weak part (Original: CheckHazardHitsBoss). A weapon
// that strikes the raised guard is destroyed and hits nothing.
bool weapon_hits_gorilla(Sim& g, unsigned slot) {
    if (g.st.slots.header(slot).is_free()) return false;
    const unsigned guard = boss_part_slot(g.st.boss.boss_guard_part_slot);
    const u16 guard_frame = g.st.slots.header(guard).frame & kFrameNumberMask;
    if (guard_frame == kGuardRaisedFrameB || guard_frame == kGuardRaisedFrameA) {
        if (test_hitbox_overlap(g, slot, guard)) {
            set_slot_frame(g, slot, kSlotFree);
            return false;
        }
    }
    return test_hitbox_overlap(g, slot, boss_part_slot(g.st.boss.boss_weak_part_slot));
}

// The weapon in `slot` struck the weak part (Original: BossHit). The gorilla loses the attack
// power the player's latest attack set; energy below 0 defeats it (exactly 0 does not).
void gorilla_hit(Sim& g, unsigned slot) {
    const u16 now = g.st.per_life.sprite_pass_counter;
    const i16 since_last_hit = static_cast<i16>(now - g.st.boss.boss_hit_tick);
    // Too soon after the last hit: nothing, and the weapon stays to hit again later.
    if (std::abs(since_last_hit) <= kHitCooldownFrames) return;
    g.st.boss.boss_hit_tick = now;
    start_sound_effect(g, boss_detail::kSoundBossHit, slot_source(g, AudioSourceKind::Record, slot));
    for (BossPartSlot& p : g.st.slots.boss_parts) p.set_flags(p.flags() | kFlagsFlash);
    g.st.per_life.player_alt_mode_flag = 0;
    increment_aggression(g);

    assets::BossBlock& boss = g.st.live.boss;
    const int damage = g.st.game.player_attack_power;
    const i16 energy = static_cast<i16>(boss.boss_energy - damage);
    boss.boss_energy = static_cast<u16>(energy);
    if (energy < 0) {
        // The weapon is not destroyed and the state timer runs on.
        boss.boss_state = kDefeated;
        g.st.per_life.boss_vel_y = static_cast<u16>(-128);
        return;
    }
    if (damage > kStaggeringDamage) {
        // Thrown back, away from the player, and up (higher when it was falling).
        const bool right_of_player = static_cast<i16>(boss.boss_x) >= static_cast<i16>(g.st.slots.player.x);
        g.st.per_life.boss_vel_x = static_cast<u16>(right_of_player ? 48 : -48);
        g.st.per_life.boss_vel_y = static_cast<u16>(static_cast<i16>(g.st.per_life.boss_vel_y) > 0 ? -128 : -64);
        boss.boss_state = kStaggered;
    }
    g.st.boss.boss_state_timer = 0;
    set_slot_frame(g, slot, kSlotFree);
}

// The player's weapons against the gorilla (Original: CheckBossHits): the club (slot 0), then
// the thrown weapons (slots 2..5); at most one hit per frame.
void check_weapon_hits(Sim& g) {
    if (weapon_hits_gorilla(g, kSlotAttack)) {
        gorilla_hit(g, kSlotAttack);
        return;
    }
    for (unsigned n = 0; n < kProjectileSlots; ++n) {
        const unsigned slot = kSlotProjectile0 + n;
        if (weapon_hits_gorilla(g, slot)) {
            gorilla_hit(g, slot);
            return;
        }
    }
}

// The aimed jump of the leap state: toward the player, as high and as fast as the distance asks,
// or a fixed long jump when the player is beyond reach (BossLevelFactor * 80 px).
void aimed_jump(Sim& g, i16 player_x) {
    const assets::BossBlock& boss = g.st.live.boss;
    PerLifeBlock& pl = g.st.per_life;
    const int reach = boss.boss_level_factor * 80;
    const i16 offset = static_cast<i16>(boss.boss_x - player_x);   // > 0: right of the player
    const int distance = std::abs(offset);
    int speed = 48;
    int vel_y = -96;
    if (distance <= reach) {
        // An 8-bit division in the original: a quotient above 255 would be a divide fault (the
        // shipped reach is at most 240 px, quotient 17).
        const int steps = distance / 14;
        if (steps > 255) unreachable_quirk("UpdateBossFight: aimed-jump divide overflow (INT 0)");
        speed = steps * 8;
        vel_y = -steps * 16;
    }
    pl.boss_vel_y = static_cast<u16>(vel_y);
    pl.boss_vel_x = static_cast<u16>(offset >= 0 ? -speed : speed);
}

// One frame of the state machine (UpdateBossFight's state dispatch). Returns false on the frame
// of the defeat: the parts are gone, so no animation and no hit test follow.
bool run_gorilla_state(Sim& g) {
    assets::BossBlock& boss = g.st.live.boss;
    BossWorkspace& w = g.st.boss;
    PerLifeBlock& pl = g.st.per_life;
    const i16 player_x = g.st.slots.player.x;
    const i16 boss_x = boss.boss_x;
    const i16 vel_y = pl.boss_vel_y;
    const bool grounded = vel_y == 0;
    const bool falling = vel_y > 0;
    const int distance = w.boss_dist_x;   // compared unsigned: 0..32768
    // The energy compares are unsigned where the original's are (the energy is never negative
    // outside the defeat).
    const u16 energy = boss.boss_energy;
    auto enter = [&](GorillaState state) {
        boss.boss_state = state;
        w.boss_state_timer = 0;
    };

    switch (boss.boss_state) {
    case kDormant:
        if (distance < kWakeDistance) {
            enter(kWatching);
        } else {
            pl.boss_counter = 0;
            w.boss_anim_ptr = tables::kBossAnimDormant;
        }
        return true;

    case kWatching:
        if (distance >= kWakeDistance) {
            boss.boss_state = kDormant;
            return true;
        }
        ++w.boss_state_timer;
        if (energy < 60) {
            boss.boss_state = kLeaping;   // quirk: the timer is kept (bosses.md 2.4)
            return true;
        }
        w.boss_anim_ptr = tables::kBossAnimWatch;
        if (w.boss_state_timer >= kWatchFrames) {
            enter(kLeaping);
            increment_aggression(g);
        } else if (pl.attack_anim_lock != 0 && (pl.sprite_pass_counter & 7) == 0) {
            // The player swinging his club nearby makes it restless (every 8th frame).
            increment_aggression(g);
        } else if (pl.boss_counter >= 10) {
            enter(kAttacking);
        } else if (pl.boss_counter > 3) {
            enter(kLeaping);
        }
        return true;

    case kLeaping:
        ++w.boss_state_timer;
        if (w.boss_state_timer < kLeapTakeoffFrame) {
            // The approach: close enough, it attacks instead.
            check_player_contact(g);
            if (distance >= 75) {
                w.boss_anim_ptr = tables::kBossAnimApproach;
            } else {
                enter(kAttacking);
            }
            return true;
        }
        if (w.boss_state_timer == kLeapTakeoffFrame) {
            // The straight leap; weak and close, it pounds instead.
            check_player_contact(g);
            pl.boss_vel_y = static_cast<u16>(kLeapVelY);
            if (energy < 40 && distance < 80) enter(kPounding);
            w.boss_anim_ptr = tables::kBossAnimLeap;
            return true;
        }
        // In the air after the leap.
        if (falling) {
            w.boss_anim_ptr =
                static_cast<i16>(energy) >= 100 ? tables::kBossAnimFallStrong : tables::kBossAnimFallWeak;
        }
        if (distance <= 80) {
            enter(kAttacking);
            pl.boss_counter = 11;
            return true;
        }
        if (w.boss_state_timer < kAimedJumpFrame) return true;
        if (w.boss_state_timer == kAimedJumpFrame) {
            w.boss_anim_ptr = tables::kBossAnimLeap;
            aimed_jump(g, player_x);
            return true;
        }
        // Landed after the aimed jump: watch again, already restless.
        if (grounded) {
            pl.boss_counter = 3;
            enter(kWatching);
        }
        return true;

    case kAttacking: {
        check_player_contact(g);
        ++w.boss_state_timer;
        // Near half its full energy the attack lasts longer.
        const int as_signed = static_cast<i16>(energy);
        const u16 attack_frames = as_signed >= 25 && as_signed <= 75 ? 154 : 66;
        if (w.boss_state_timer > attack_frames) {
            enter(kLeaping);
            return true;
        }
        if (!grounded) {
            w.boss_anim_ptr = falling ? tables::kBossAnimAttackFall : tables::kBossAnimLeap;
            return true;
        }
        if (distance >= 100) {
            // A hop toward the player.
            pl.boss_vel_y = static_cast<u16>(-81);
            pl.boss_vel_x = static_cast<u16>(player_x > boss_x ? 80 : -80);
            return true;
        }
        if (distance <= 25) {
            w.boss_anim_ptr = tables::kBossAnimAttackClose;
            return true;
        }
        if (distance <= 35) {
            enter(kPounding);
            return true;
        }
        if (pl.boss_counter == 0) enter(kRetreating);   // calmed down: it backs off
        w.boss_anim_ptr = tables::kBossAnimAttackMid;
        return true;
    }

    case kPounding:
        check_player_contact(g);
        ++w.boss_state_timer;
        if (w.boss_state_timer > kPoundFrames) {
            enter(kAttacking);
            return true;
        }
        w.boss_anim_ptr = tables::kBossAnimPound;
        if (grounded) pl.shake_magnitude = boss_detail::kStompShake;
        return true;

    case kStaggered:
        ++w.boss_state_timer;
        if (w.boss_state_timer > kStaggerFrames) {
            enter(kWatching);
            return true;
        }
        w.boss_anim_ptr = tables::kBossAnimStagger;
        return true;

    case kDefeated:
        w.boss_anim_ptr = tables::kBossAnimDefeatRise;
        if (vel_y < 0) return true;
        // At the top of the rise: the gorilla bursts into debris and leaves the key. Slot 103
        // always holds the strike part.
        boss.boss_state = assets::kBossInactive;
        for (unsigned n = 0; n < kBossPartSlots; ++n) set_slot_frame(g, kSlotBossPart0 + n, kSlotFree);
        g.st.scratch.effect_origin_x = g.st.slots.boss_parts[0].x;
        g.st.scratch.effect_origin_y = g.st.slots.boss_parts[0].y;
        boss_detail::spawn_defeat_debris(g);
        return false;

    case kRetreating:
        ++w.boss_state_timer;
        if (w.boss_state_timer > kRetreatFrames) {
            boss.boss_state = kWatching;   // the timer is not reset
            return true;
        }
        w.boss_anim_ptr = tables::kBossAnimLeap;
        if (grounded) {
            pl.boss_vel_y = static_cast<u16>(-97);
            pl.boss_vel_x = static_cast<u16>(player_x > boss_x ? -48 : 48);
            return true;
        }
        if (falling) w.boss_anim_ptr = tables::kBossAnimFallStrong;
        return true;

    default:
        return true;
    }
}

// The gorilla's motion: its velocity, the walls of its arena (BossMinX..BossMaxX, never below
// 0), the ground it lands on and gravity.
void move_gorilla(Sim& g) {
    assets::BossBlock& boss = g.st.live.boss;
    PerLifeBlock& pl = g.st.per_life;
    const i16 vel_x = pl.boss_vel_x;
    const i16 vel_y = pl.boss_vel_y;

    // Blocked by a wall, it keeps its speed and stays where it is.
    const i16 new_x = static_cast<i16>(boss.boss_x + (vel_x >> 4));
    if (new_x >= 0 && new_x >= static_cast<i16>(boss.boss_min_x) && new_x <= static_cast<i16>(boss.boss_max_x))
        boss.boss_x = static_cast<u16>(new_x);

    boss.boss_y = static_cast<u16>(boss.boss_y + (vel_y >> 4));
    bool on_ground = false;
    if (vel_y >= 0) {
        // The map cell under its feet (the map is 256 columns wide; each coordinate wraps there).
        const unsigned column = (boss.boss_x >> 4) & 0xFFu;
        const unsigned row = (boss.boss_y >> 4) & 0xFFu;
        on_ground = g.st.level.tables.ground_type_table[g.st.level.map[row * 256 + column]] != 0;
    }
    if (on_ground) {
        boss.boss_y = static_cast<u16>(boss.boss_y & 0xFFF0);   // onto the tile's top edge
        if (vel_y != 0) pl.shake_magnitude = boss_detail::kLandingShake;
        pl.boss_vel_y = 0;
        pl.boss_vel_x = 0;
    } else if (vel_y < kTerminalFallVelY) {
        pl.boss_vel_y = static_cast<u16>(vel_y + kGravity);
    }
}

// The animation script: one op byte per frame (the pose, bit 6 its lowered variant); a byte with
// bit 7 set is a signed jump of the cursor and costs no frame. A new script from the state
// machine restarts the cursor.
u8 next_animation_op(Sim& g) {
    BossWorkspace& w = g.st.boss;
    const BossAnimRef script = w.boss_anim_ptr;
    if (g.st.per_life.boss_anim_latch != script) {
        g.st.per_life.boss_anim_latch = script;
        w.boss_anim_cursor = script;
    }
    auto byte_at = [](BossAnimRef r) {
        if (r.index >= tables::kBossAnimScripts.size()) unreachable_quirk("BossAnimCursor outside BossAnimScripts");
        return tables::kBossAnimScripts[r.index];
    };
    u8 op = byte_at(w.boss_anim_cursor);
    while (op & kAnimJump) {
        const int jump = op - 256;   // bytes 80h..FFh: -128..-1
        w.boss_anim_cursor.index = static_cast<u16>(w.boss_anim_cursor.index + jump);
        op = byte_at(w.boss_anim_cursor);
    }
    ++w.boss_anim_cursor.index;
    return op;
}

}  // namespace

// Original: UpdateBossFight.
void update_boss_fight(Sim& g) {
    assets::BossBlock& boss = g.st.live.boss;
    BossWorkspace& w = g.st.boss;

    // The gauge shows while the gorilla was drawn last frame (slot 103, its strike part) and is
    // not defeated.
    const SlotHeader& front = g.st.slots.boss_parts[0];
    const bool shown = !front.is_free() && boss.boss_state != kDefeated && (front.frame & kFrameDrawn);
    boss_detail::set_gauge_sprites(g, shown ? boss.boss_energy / 8u : 0u);

    move_gorilla(g);

    // Facing and distance (BossMirrored compares unsigned).
    const u16 player_x = g.st.slots.player.x;
    w.boss_mirrored = boss.boss_x < player_x ? 1 : 0;
    const int distance = std::abs(static_cast<i16>(player_x - boss.boss_x));
    w.boss_dist_x = static_cast<u16>(distance);
    if (distance > kActiveRangeX) return;
    if (std::abs(static_cast<i16>(g.st.slots.player.y - boss.boss_y)) > kActiveRangeY) return;

    if (!run_gorilla_state(g)) return;

    const u8 op = next_animation_op(g);
    w.boss_op_byte = op;
    w.boss_pose[0].x = boss.boss_x;
    w.boss_pose[0].y = boss.boss_y;
    boss_detail::place_boss_parts(g, static_cast<u8>(op & ~boss_detail::kLoweredPose));
    check_weapon_hits(g);
}

}  // namespace pre2
