// The gorilla: the sprite boss of levels 2 and 8 (bosses.md 2, 5; recon c/objects.c
// UpdateBossFight and its helpers).
//
// The gorilla is five sprites on a skeleton (boss_pose.cpp) around an anchor that moves with a
// velocity and gravity of its own. A state machine picks what it does each frame (watch, leap,
// attack, pound, ...) and which animation script runs; the script picks the pose. The player can
// hurt it only by hitting its head; its strike and guard arms hurt the player, and the head is
// a bounce pad when landed on.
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
constexpr i16 kGaugeY = 170;
constexpr u8 kBossMusicSlot = 0x0D;   // resource slot of MONSTER.TRK

constexpr u16 kLighterFrame = 0x0063;  // the lighter, which opens the exit

}  // namespace

void knock_back_sliding(Sim& g, i16 vel_x, i16 vel_y) {
    knock_back_player(g, vel_x, vel_y);
    g.st.slots.player.motion_shift = kKnockbackTraction;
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
        g.st.slots.gauge[i].x = wrap16(kGaugeLeftX + kGaugeSpacing * static_cast<int>(i));
        g.st.slots.gauge[i].y = kGaugeY;
    }
}

void spawn_defeat_pickups(Sim& g, i16 origin_x, i16 origin_y) {
    struct Offset {
        int x, y;
    };
    constexpr Offset kFans[] = {{0, 0}, {32, 32}, {-32, 32}, {-64, -32}};
    i16 x = origin_x;
    i16 y = origin_y;
    for (const Offset& o : kFans) {
        x = wrap16(origin_x + o.x);
        y = wrap16(origin_y + o.y);
        spawn_four_pickups(g, x, y);
    }
    // The lighter falls where the last fan started.
    spawn_effect_burst(g, Burst{x, y, kLighterFrame}, 0, 0, 1);
}

}  // namespace boss_detail

namespace {

using boss_detail::kAnimJump;
using boss_detail::kBounceVelY;
using boss_detail::kHighBounceVelY;

// BossState: what the gorilla is doing (bosses.md 2.4). assets::kBossInactive: no gorilla, or
// defeated.
enum GorillaState : u8 {
    kDormant = 0,      // the player is far away
    kWatching = 1,     // facing the player, growing restless
    kLeaping = 2,      // the approach, the straight leap and the jump aimed at the player
    kAttacking = 3,    // close combat: hops toward the player, swings, pounds or retreats
    kPounding = 4,     // pounds the ground, shaking the screen
    kStaggered = 5,    // knocked back by a heavy hit
    kDefeated = 6,     // rising after the killing hit; the pickups and the lighter at the top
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
constexpr i16 kLeapVelY = -224;

// Frames of the guard arm raised: a weapon striking it is destroyed.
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
    src.x = h.x;
    src.y = h.y;
    src.slot = static_cast<u8>(slot);
    return src;
}

// The gorilla's aggression (BossCounter) grows by one, up to 255 (Original: IncrementBossCounter).
void increment_aggression(Sim& g) { g.st.boss.fight.aggression = sat_inc8(g.st.boss.fight.aggression); }

// A strike or guard arm that was drawn last frame and overlaps the player hurts him: one energy
// step, a knock-back away from the gorilla, and the gorilla calms down by 4 - BossLevelFactor
// (Original: ApplyBossPartContact). There is no hurt-countdown test: the part drains every frame
// it overlaps.
void part_hurts_player(Sim& g, unsigned slot) {
    const SlotHeader& part = g.st.slots.header(slot);
    if (part.is_free() || !part.drawn() || !test_hitbox_overlap(g, kSlotPlayer, slot)) return;
    const assets::BossBlock& boss = g.st.live.boss;
    // The aggression counter is a byte: a result with its sign bit set (below 0, or a counter
    // that was above 127) becomes 0.
    const u8 calm_down = static_cast<u8>(4 - boss.boss_level_factor);
    const u8 aggression = static_cast<u8>(g.st.boss.fight.aggression - calm_down);
    g.st.boss.fight.aggression = aggression >= 0x80 ? 0 : aggression;
    drain_player_energy(g);
    start_sound_effect(g, Sfx::Hurt, slot_source(g, AudioSourceKind::Boss, slot));
    const i16 player_x = g.st.slots.player.x;
    const i16 boss_x = boss.boss_x;
    boss_detail::knock_back_sliding(g, player_x < boss_x ? -128 : 128, -128);
    g.st.per_life.player.flight = 0;
}

// The gorilla's touch (Original: CheckPlayerBossContact), with the part slots of the previous
// frame's pose: the strike and guard arms hurt the player; landing on the head bounces him,
// higher and with a sound while up is held.
void check_player_contact(Sim& g) {
    if (g.st.per_life.outcome.respawn.running()) return;
    part_hurts_player(g, boss_part_slot(g.st.boss.boss_strike_arm_slot));
    part_hurts_player(g, boss_part_slot(g.st.boss.boss_guard_arm_slot));
    const unsigned head = boss_part_slot(g.st.boss.boss_head_slot);
    const Overlap touch = test_hitbox_overlap(g, kSlotPlayer, head);
    if (!touch || !touch.landing) return;
    i16 bounce = kBounceVelY;
    if (g.st.input.input_up) {
        bounce = kHighBounceVelY;
        start_sound_effect(g, Sfx::Bounce, slot_source(g, AudioSourceKind::Boss, head));
    }
    g.st.slots.player.vel_y = bounce;
}

// Whether the live weapon in `slot` hits the head (Original: CheckHazardHitsBoss). A weapon
// that strikes the raised guard is destroyed and hits nothing. Unlike the creatures' and the
// tree's, these tests measure the weapon with a body's reach (half the width).
bool weapon_hits_gorilla(Sim& g, unsigned slot) {
    if (g.st.slots.header(slot).is_free()) return false;
    const unsigned guard = boss_part_slot(g.st.boss.boss_guard_arm_slot);
    const u16 guard_frame = g.st.slots.header(guard).frame_number();
    if (guard_frame == kGuardRaisedFrameB || guard_frame == kGuardRaisedFrameA) {
        if (test_hitbox_overlap(g, slot, guard)) {
            set_slot_frame(g, slot, kSlotFree);
            return false;
        }
    }
    return static_cast<bool>(test_hitbox_overlap(g, slot, boss_part_slot(g.st.boss.boss_head_slot)));
}

// The weapon in `slot` struck the head (Original: BossHit). The gorilla loses the attack
// power the player's latest attack set; energy below 0 defeats it (exactly 0 does not).
void gorilla_hit(Sim& g, unsigned slot) {
    const u16 now = g.st.per_life.clock.sprite_pass_counter;
    const i16 since_last_hit = static_cast<i16>(now - g.st.boss.boss_hit_tick);
    // Too soon after the last hit: nothing, and the weapon stays to hit again later.
    if (std::abs(since_last_hit) <= kHitCooldownFrames) return;
    g.st.boss.boss_hit_tick = now;
    start_sound_effect(g, Sfx::Pickup, slot_source(g, AudioSourceKind::Record, slot));
    for (BossPartSlot& p : g.st.slots.boss_parts) p.request_flash();
    g.st.per_life.player.has_glider = false;
    increment_aggression(g);

    assets::BossBlock& boss = g.st.live.boss;
    const int damage = g.st.game.player_attack_power;
    boss.boss_energy = wrap16(boss.boss_energy - damage);
    if (boss.boss_energy < 0) {
        // The weapon is not destroyed and the state timer runs on.
        boss.boss_state = kDefeated;
        g.st.boss.fight.vel_y = -128;
        return;
    }
    if (damage > kStaggeringDamage) {
        // Thrown back, away from the player, and up (higher when it was falling).
        const bool right_of_player = boss.boss_x >= g.st.slots.player.x;
        g.st.boss.fight.vel_x = right_of_player ? 48 : -48;
        g.st.boss.fight.vel_y = g.st.boss.fight.vel_y > 0 ? -128 : -64;
        boss.boss_state = kStaggered;
    }
    g.st.boss.boss_state_timer = 0;
    set_slot_frame(g, slot, kSlotFree);
}

// The player's weapons against the gorilla (Original: CheckBossHits): the club (slot 0), then
// the thrown weapons (slots 2..5); at most one hit per frame.
void check_weapon_hits(Sim& g) {
    if (weapon_hits_gorilla(g, kSlotOverlay)) {
        gorilla_hit(g, kSlotOverlay);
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
    GorillaFight& fight = g.st.boss.fight;
    const int reach = boss.boss_level_factor * 80;
    const i16 offset = wrap16(boss.boss_x - player_x);   // > 0: right of the player
    const int distance = std::abs(offset);
    i16 speed = 48;
    i16 vel_y = -96;
    if (distance <= reach) {
        // An 8-bit division in the original: a quotient above 255 would be a divide fault (the
        // shipped reach is at most 240 px, quotient 17).
        const int steps = distance / 14;
        if (steps > 255) unreachable_quirk("UpdateBossFight: aimed-jump divide overflow (INT 0)");
        speed = wrap16(steps * 8);
        vel_y = wrap16(-steps * 16);
    }
    fight.vel_y = vel_y;
    fight.vel_x = offset >= 0 ? -speed : speed;
}

// One frame of the state machine, as the frame began: what every state reads.
struct GorillaFrame {
    Sim& g;
    assets::BossBlock& boss;
    BossWorkspace& w;
    GorillaFight& fight;
    i16 player_x;
    i16 boss_x;
    i16 vel_y;
    bool grounded;          // vel_y == 0
    bool falling;           // vel_y > 0
    int distance;           // BossDistX, compared unsigned: 0..32768
    // The energy is compared unsigned where the original compares it so (below 60, below 40); the
    // energy is never negative outside the defeat.
    u16 energy_unsigned;

    void enter(GorillaState state) const {
        boss.boss_state = state;
        w.boss_state_timer = 0;
    }
};

void dormant(const GorillaFrame& f) {
    if (f.distance < kWakeDistance) {
        f.enter(kWatching);
    } else {
        f.fight.aggression = 0;
        f.w.boss_anim_request = tables::kBossAnimDormant;
    }
}

void watching(const GorillaFrame& f) {
    const PerLifeBlock& pl = f.g.st.per_life;
    if (f.distance >= kWakeDistance) {
        f.boss.boss_state = kDormant;
        return;
    }
    ++f.w.boss_state_timer;
    if (f.energy_unsigned < 60) {
        f.boss.boss_state = kLeaping;   // quirk: the timer is kept (bosses.md 2.4)
        return;
    }
    f.w.boss_anim_request = tables::kBossAnimWatch;
    if (f.w.boss_state_timer >= kWatchFrames) {
        f.enter(kLeaping);
        increment_aggression(f.g);
    } else if (pl.player.attack_anim_lock != 0 && (pl.clock.sprite_pass_counter & 7) == 0) {
        // The player swinging his club nearby makes it restless (every 8th frame).
        increment_aggression(f.g);
    } else if (f.fight.aggression >= 10) {
        f.enter(kAttacking);
    } else if (f.fight.aggression > 3) {
        f.enter(kLeaping);
    }
}

void leaping(const GorillaFrame& f) {
    BossWorkspace& w = f.w;
    ++w.boss_state_timer;
    if (w.boss_state_timer < kLeapTakeoffFrame) {
        // The approach: close enough, it attacks instead.
        check_player_contact(f.g);
        if (f.distance >= 75) {
            w.boss_anim_request = tables::kBossAnimApproach;
        } else {
            f.enter(kAttacking);
        }
        return;
    }
    if (w.boss_state_timer == kLeapTakeoffFrame) {
        // The straight leap; weak and close, it pounds instead.
        check_player_contact(f.g);
        f.fight.vel_y = kLeapVelY;
        if (f.energy_unsigned < 40 && f.distance < 80) f.enter(kPounding);
        w.boss_anim_request = tables::kBossAnimLeap;
        return;
    }
    // In the air after the leap.
    if (f.falling) {
        w.boss_anim_request = f.boss.boss_energy >= 100 ? tables::kBossAnimFallStrong : tables::kBossAnimFallWeak;
    }
    if (f.distance <= 80) {
        f.enter(kAttacking);
        f.fight.aggression = 11;
        return;
    }
    if (w.boss_state_timer < kAimedJumpFrame) return;
    if (w.boss_state_timer == kAimedJumpFrame) {
        w.boss_anim_request = tables::kBossAnimLeap;
        aimed_jump(f.g, f.player_x);
        return;
    }
    // Landed after the aimed jump: watch again, already restless.
    if (f.grounded) {
        f.fight.aggression = 3;
        f.enter(kWatching);
    }
}

void attacking(const GorillaFrame& f) {
    BossWorkspace& w = f.w;
    check_player_contact(f.g);
    ++w.boss_state_timer;
    // Near half its full energy the attack lasts longer.
    const u16 attack_frames = f.boss.boss_energy >= 25 && f.boss.boss_energy <= 75 ? 154 : 66;
    if (w.boss_state_timer > attack_frames) {
        f.enter(kLeaping);
        return;
    }
    if (!f.grounded) {
        w.boss_anim_request = f.falling ? tables::kBossAnimAttackFall : tables::kBossAnimLeap;
        return;
    }
    if (f.distance >= 100) {
        // A hop toward the player.
        f.fight.vel_y = -81;
        f.fight.vel_x = f.player_x > f.boss_x ? 80 : -80;
        return;
    }
    if (f.distance <= 25) {
        w.boss_anim_request = tables::kBossAnimAttackClose;
        return;
    }
    if (f.distance <= 35) {
        f.enter(kPounding);
        return;
    }
    if (f.fight.aggression == 0) f.enter(kRetreating);   // calmed down: it backs off
    w.boss_anim_request = tables::kBossAnimAttackMid;
}

void pounding(const GorillaFrame& f) {
    check_player_contact(f.g);
    ++f.w.boss_state_timer;
    if (f.w.boss_state_timer > kPoundFrames) {
        f.enter(kAttacking);
        return;
    }
    f.w.boss_anim_request = tables::kBossAnimPound;
    if (f.grounded) f.g.st.per_life.shake.magnitude = boss_detail::kStompShake;
}

void staggered(const GorillaFrame& f) {
    ++f.w.boss_state_timer;
    if (f.w.boss_state_timer > kStaggerFrames) {
        f.enter(kWatching);
        return;
    }
    f.w.boss_anim_request = tables::kBossAnimStagger;
}

// Returns false at the top of the rise, the frame of the defeat.
bool defeated(const GorillaFrame& f) {
    Sim& g = f.g;
    f.w.boss_anim_request = tables::kBossAnimDefeatRise;
    if (f.vel_y < 0) return true;
    // At the top of the rise: the gorilla bursts into pickups and leaves the lighter. Slot 103
    // always holds the strike arm.
    f.boss.boss_state = assets::kBossInactive;
    for (unsigned n = 0; n < kBossPartSlots; ++n) set_slot_frame(g, kSlotBossPart0 + n, kSlotFree);
    boss_detail::spawn_defeat_pickups(g, g.st.slots.boss_parts[0].x, g.st.slots.boss_parts[0].y);
    return false;
}

void retreating(const GorillaFrame& f) {
    BossWorkspace& w = f.w;
    ++w.boss_state_timer;
    if (w.boss_state_timer > kRetreatFrames) {
        f.boss.boss_state = kWatching;   // the timer is not reset
        return;
    }
    w.boss_anim_request = tables::kBossAnimLeap;
    if (f.grounded) {
        f.fight.vel_y = -97;
        f.fight.vel_x = f.player_x > f.boss_x ? -48 : 48;
        return;
    }
    if (f.falling) w.boss_anim_request = tables::kBossAnimFallStrong;
}

// One frame of the state machine (UpdateBossFight's state dispatch). Returns false on the frame
// of the defeat: the parts are gone, so no animation and no hit test follow.
bool run_gorilla_state(Sim& g) {
    assets::BossBlock& boss = g.st.live.boss;
    const i16 vel_y = g.st.boss.fight.vel_y;
    const GorillaFrame f{g, boss, g.st.boss, g.st.boss.fight, g.st.slots.player.x, boss.boss_x, vel_y, vel_y == 0, vel_y > 0,
                         g.st.boss.boss_dist_x, as_unsigned(boss.boss_energy)};
    switch (boss.boss_state) {
    case kDormant: dormant(f); return true;
    case kWatching: watching(f); return true;
    case kLeaping: leaping(f); return true;
    case kAttacking: attacking(f); return true;
    case kPounding: pounding(f); return true;
    case kStaggered: staggered(f); return true;
    case kDefeated: return defeated(f);
    case kRetreating: retreating(f); return true;
    default: return true;
    }
}

// The gorilla's motion: its velocity, the walls of its arena (BossMinX..BossMaxX, never below
// 0), the ground it lands on and gravity.
void move_gorilla(Sim& g) {
    assets::BossBlock& boss = g.st.live.boss;
    PerLifeBlock& pl = g.st.per_life;
    GorillaFight& fight = g.st.boss.fight;
    const i16 vel_x = fight.vel_x;
    const i16 vel_y = fight.vel_y;

    // Blocked by a wall, it keeps its speed and stays where it is.
    const i16 new_x = wrap16(boss.boss_x + (vel_x >> 4));
    if (new_x >= 0 && new_x >= boss.boss_min_x && new_x <= boss.boss_max_x) boss.boss_x = new_x;

    boss.boss_y = wrap16(boss.boss_y + (vel_y >> 4));
    bool on_ground = false;
    if (vel_y >= 0) {
        // The map cell under its feet (the map is 256 columns wide; each coordinate wraps there).
        const unsigned column = (boss.boss_x >> 4) & 0xFFu;
        const unsigned row = (boss.boss_y >> 4) & 0xFFu;
        on_ground = g.st.level.tables.ground_type_table[g.st.level.map[row * 256 + column]] != 0;
    }
    if (on_ground) {
        boss.boss_y = wrap16(boss.boss_y & ~0x0F);   // onto the tile's top edge
        if (vel_y != 0) pl.shake.magnitude = boss_detail::kLandingShake;
        fight.vel_y = 0;
        fight.vel_x = 0;
    } else if (vel_y < kTerminalFallVelY) {
        fight.vel_y = wrap16(vel_y + kGravity);
    }
}

// The animation script: one op byte per frame (the pose, bit 6 its lowered variant); a byte with
// bit 7 set is a signed jump of the cursor and costs no frame. A new script from the state
// machine restarts the cursor.
u8 next_animation_op(Sim& g) {
    BossWorkspace& w = g.st.boss;
    const BossAnimRef script = w.boss_anim_request;
    if (g.st.boss.fight.anim_latch != script) {
        g.st.boss.fight.anim_latch = script;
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

    // The gauge shows while the gorilla was drawn last frame (slot 103, its strike arm) and is
    // not defeated.
    const SlotHeader& front = g.st.slots.boss_parts[0];
    const bool shown = !front.is_free() && boss.boss_state != kDefeated && front.drawn();
    // The gauge reads the energy unsigned (a sprite per 8 points).
    boss_detail::set_gauge_sprites(g, shown ? as_unsigned(boss.boss_energy) / 8u : 0u);

    move_gorilla(g);

    // Facing and distance. BossMirrored compares the positions unsigned, as the original does.
    const i16 player_x = g.st.slots.player.x;
    w.boss_mirrored = as_unsigned(boss.boss_x) < as_unsigned(player_x);
    const int distance = std::abs(wrap16(player_x - boss.boss_x));
    w.boss_dist_x = static_cast<u16>(distance);
    if (distance > kActiveRangeX) return;
    if (std::abs(wrap16(g.st.slots.player.y - boss.boss_y)) > kActiveRangeY) return;

    if (!run_gorilla_state(g)) return;

    const u8 op = next_animation_op(g);
    w.boss_op_byte = op;
    w.boss_pose[0].x = boss.boss_x;
    w.boss_pose[0].y = boss.boss_y;
    boss_detail::place_boss_parts(g, static_cast<u8>(op & ~boss_detail::kLoweredPose));
    check_weapon_hits(g);
}

}  // namespace pre2
