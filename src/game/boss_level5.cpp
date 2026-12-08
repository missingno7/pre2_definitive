// The level-5 sequence (recon c/objects.c UpdateLevel5Sequence, MODULE3 cs:6D34; bosses.md 3).
#include "game/boss.hpp"

#include "core/trap.hpp"
#include "game/boss_internal.hpp"
#include "game/effects.hpp"
#include "game/objects.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/tables/boss.hpp"

namespace pre2 {
namespace {

using boss_detail::set_slot_frame;

inline constexpr unsigned kSlotPartC = kSlotBossPart0;       // 103
inline constexpr unsigned kSlotPartB2 = kSlotBossPart0 + 1;  // 104
inline constexpr unsigned kSlotPartB1 = kSlotBossPart0 + 2;  // 105
inline constexpr unsigned kSlotPartA2 = kSlotBossPart0 + 3;  // 106
inline constexpr unsigned kSlotPartA1 = kSlotBossPart0 + 4;  // 107

// The player hurt block shared by the leaf hit, the part-A crush and the right wall.
void hurt_player(Sim& g, u16 vel_y, u16 vel_x) {
    PlayerSlot& p = g.st.slots.player;
    p.blink = 0x2C;   // PlayerHurtTimer
    g.st.per_life.attack_anim_lock = 0;
    p.vel_y = vel_y;
    p.motion_shift = 3;
    p.vel_x = vel_x;
}

void place_part(Sim& g, unsigned slot, const tables::Level5Pose& pose) {
    SlotHeader& h = g.st.slots.header(slot);
    h.x = pose.x;
    h.y = pose.y;
}

// Part A pose row (Level5PartAPoses + 0Ch * pose, 8-bit mul).
const std::array<tables::Level5Pose, 2>& part_a_row(u8 pose) {
    // quirk: row FFh after a phase-2 hit at pose 0 reads the scan-code text (bosses.md 3.3); a
    // second hit on the frame the pose becomes FFh takes it to FEh. Both rows place the parts off
    // the map, out of reach of any weapon, so the pose cannot go lower.
    if (pose == 0xFF) return tables::kLevel5PartAPoseRowFF;
    if (pose == 0xFE) return tables::kLevel5PartAPoseRowFE;
    if (pose >= tables::kLevel5PartAPoses.size()) unreachable_quirk("Level5PartAPose outside 0..3, FEh and FFh");
    return tables::kLevel5PartAPoses[pose];
}

}  // namespace

// UpdateLevel5Sequence (cs:6D34).
void update_level5_sequence(Sim& g) {
    Level5State& l5 = g.st.level5;
    PlayerSlot& player = g.st.slots.player;
    if (l5.level5_phase > 2) unreachable_quirk("UpdateLevel5Sequence with Level5Phase > 2");

    boss_detail::set_gauge_sprites(g, static_cast<u16>((2u - l5.level5_phase) << 1));

    // The leaves and their mirror slots 98..102.
    for (unsigned n = 0; n < kL5MirrorSlots; ++n) {
        L5Projectile& leaf = g.st.life.l5_projectiles[n];
        const unsigned mirror = kSlotL5Mirror0 + n;
        u16 bp = leaf.frame;
        if (bp == kSlotFree) continue;
        // quirk: the first test of a new leaf uses the mirror slot's stale position and frame
        // (bosses.md 3.3 step 2).
        bool hit = false;
        if (g.st.per_life.respawn_state == 0) hit = test_hitbox_overlap(g, kSlotPlayer, mirror);
        if (hit) {
            hurt_player(g, 0xFF80, 0xFF80);
            drain_player_energy(g);
            bp = kSlotFree;
            leaf.frame = bp;
        } else {
            u16 dx = sar16(leaf.vel_y, 4);
            leaf.y = w16(leaf.y + dx);
            leaf.drift = w16(leaf.drift + sx8(leaf.drift_step));
            dx = leaf.drift;
            if (s16(dx) >= 0x20 || s16(dx) < -0x20) leaf.drift_step = neg8(leaf.drift_step);
            dx = sar16(leaf.drift, 4);
            if (dx != 0) bp = w16(bp + (s16(dx) > 0 ? 1 : 2));
            leaf.x = w16(leaf.x + dx);
            TerrainSlot& m = g.st.slots.terrain[mirror - kSlotTerrain0];
            m.x = leaf.x;
            m.y = leaf.y;
            if (s16(leaf.y) > 0x7D8) {
                bp = kSlotFree;
                leaf.frame = bp;
            }
        }
        set_slot_frame(g, mirror, bp);
    }

    // loc_6DDE: the part poses. Slots 104/105 are first emptied, then set while Level5Phase < 2;
    // only the final frame word is written (no read in between).
    u16 f105 = kSlotFree;
    u16 f104 = kSlotFree;
    if (l5.level5_phase < 2) {
        if (l5.level5_part_b_pose >= tables::kLevel5PartBPoses.size())
            unreachable_quirk("Level5PartBPose outside 0..3");
        const auto& row = tables::kLevel5PartBPoses[l5.level5_part_b_pose];
        place_part(g, kSlotPartB1, row[0]);
        f105 = row[0].frame;
        place_part(g, kSlotPartB2, row[1]);
        f104 = row[1].frame;
    }
    set_slot_frame(g, kSlotPartB1, f105);
    set_slot_frame(g, kSlotPartB2, f104);
    {
        const auto& row = part_a_row(l5.level5_part_a_pose);
        place_part(g, kSlotPartA1, row[0]);
        set_slot_frame(g, kSlotPartA1, row[0].frame);
        place_part(g, kSlotPartA2, row[1]);
        set_slot_frame(g, kSlotPartA2, row[1].frame);
    }
    {
        if (l5.level5_part_c_frame >= tables::kLevel5PartCFrames.size())
            unreachable_quirk("Level5PartCFrame outside 0..2");
        const tables::Level5Pose& c = tables::kLevel5PartCFrames[l5.level5_part_c_frame];
        place_part(g, kSlotPartC, c);
        set_slot_frame(g, kSlotPartC, l5.level5_phase == 0 ? c.frame : kSlotFree);
    }
    if (!(lo8(g.st.per_life.sprite_pass_counter) & 3)) {
        u8 al = static_cast<u8>(l5.level5_part_c_frame + 1);
        if (al > 2) al = 0;
        l5.level5_part_c_frame = al;
    }

    // Recoil, rest or a pose step.
    bool stepped = false;
    if (l5.level5_hit_recoil == 1) {
        l5.level5_part_b_pose = 2;
        l5.level5_part_a_pose = static_cast<u8>(l5.level5_part_a_pose - 1);
        l5.level5_step_timer = static_cast<u8>(l5.level5_step_timer + 5);
    }
    if (l5.level5_hit_recoil != 0) {
        l5.level5_hit_recoil = static_cast<u8>(l5.level5_hit_recoil - 1);
    } else if (l5.level5_step_timer == 0) {
        stepped = true;
        u8 al = static_cast<u8>(l5.level5_part_b_pose + 1);
        if (al > 2) al = 0;
        l5.level5_part_b_pose = al;
        al = static_cast<u8>(l5.level5_part_a_pose + 1);
        if (al > 2) al = 0;
        l5.level5_part_a_pose = al;
        u8 ah = 1;
        if (al != 1) {
            ah = 3;
            g.st.per_life.shake_magnitude = 4;
            player.x = w16(player.x + 2);
            for (L5Projectile& p : g.st.life.l5_projectiles) {
                if (p.frame != kSlotFree) continue;
                p.frame = 0x01B3;
                p.y = w16(player.y - 0x96);
                const u8 r = next_wind_random(g);
                u8 t = static_cast<u8>(r & 0x7C);
                if (t & 4) t = neg8(t);
                p.x = w16(sx8(t) + player.x);
                const u16 vel = static_cast<u16>((r & 3) + 1);
                p.vel_y = w16(vel << 4);
                p.drift = 0;
                p.drift_step = 4;
                break;
            }
        }
        l5.level5_step_timer = ah;
        l5.level5_steps_left = static_cast<u8>(l5.level5_steps_left - 1);
        if (l5.level5_steps_left == 0) {
            // quirk: a draw of 0 wraps to 255 steps before the next rest (bosses.md 3.3).
            l5.level5_steps_left = static_cast<u8>((next_wind_random(g) & 0x0F) << 3);
            l5.level5_step_timer = static_cast<u8>(((next_wind_random(g) & 0x0F) << 3) + 0x40);
            l5.level5_part_b_pose = 0;
        }
    }

    bool contacts = g.st.per_life.respawn_state == 0;   // loc_6F3C / loc_6F8F: else loc_70CB
    if (contacts) {
        bool crushed = false;
        if (stepped) {
            // loc_6F3C: part A on a step frame.
            if (test_hitbox_overlap(g, kSlotPlayer, kSlotPartA1) || test_hitbox_overlap(g, kSlotPlayer, kSlotPartA2)) {
                crushed = true;
                if (s16(player.y) > 0x7BB) {
                    player.vel_y = 0xFF60;
                    player.blink = 0x2C;
                    g.st.per_life.attack_anim_lock = 0;
                    player.motion_shift = 3;
                    player.vel_x = 0xFF80;
                    drain_player_energy(g);
                    drain_player_energy(g);
                    drain_player_energy(g);
                } else {
                    player.vel_y = 0xFF60;
                }
            }
        }
        if (!crushed) {
            // loc_6F8F: the bounce on part A (its RespawnState test repeats the one above).
            if (test_hitbox_overlap(g, kSlotPlayer, kSlotPartA1) && g.st.scratch.landing_flag != 0)
                player.vel_y = g.st.input.input_up != 0 ? 0xFF80 : 0xFFC0;
        }

        // loc_6FBB: weapon hits on the phase target (slot 103 + 2 * phase), full-width boxes.
        const unsigned target = kSlotBossPart0 + 2u * lo8(l5.level5_phase);
        unsigned attacker = 0;
        bool hit = false;
        auto try_attacker = [&](unsigned slot) {
            if (g.st.slots.header(slot).frame == kSlotFree) return false;
            g.st.scratch.follower_overlap_mode = 1;
            const bool h = test_hitbox_overlap(g, target, slot);
            g.st.scratch.follower_overlap_mode = 0;
            return h;
        };
        if (try_attacker(kSlotAttack)) {
            hit = true;
            attacker = kSlotAttack;
        } else {
            for (unsigned n = 0; n < kProjectileSlots; ++n) {
                if (try_attacker(kSlotProjectile0 + n)) {
                    hit = true;
                    attacker = kSlotProjectile0 + n;
                    break;
                }
            }
        }
        if (hit) {  // loc_7001
            set_slot_frame(g, target, w16(g.st.slots.header(target).frame ^ kFrameFlash));
            if (l5.level5_phase != 0)
                set_slot_frame(g, target - 1, w16(g.st.slots.header(target - 1).frame ^ kFrameFlash));
            set_slot_frame(g, attacker, kSlotFree);
            l5.level5_hit_recoil = 6;
            if (l5.level5_phase < 2) {
                l5.level5_part_b_pose = 3;
                l5.level5_part_a_pose = 3;
            }
            l5.level5_hits_left = static_cast<u8>(l5.level5_hits_left - 1);
            if (l5.level5_hits_left == 0) {
                l5.level5_hits_left = 7;
                l5.level5_phase = w16(l5.level5_phase + 1);
                if (l5.level5_phase == 3) {
                    g.st.scratch.effect_origin_x = w16(g.st.slots.header(kSlotPartC).x - 0xC8);
                    g.st.scratch.effect_origin_y = g.st.slots.header(kSlotPartC).y;
                    boss_detail::spawn_defeat_debris(g);
                    for (unsigned n = 0; n < kL5MirrorSlots; ++n) set_slot_frame(g, kSlotL5Mirror0 + n, kSlotFree);
                    for (unsigned n = 0; n < kBossPartSlots; ++n) set_slot_frame(g, kSlotBossPart0 + n, kSlotFree);
                }
            }
        }

        // loc_70A5: the right wall.
        if (s16(player.x) > 0x3D8) {
            hurt_player(g, 0xFF70, 0xFF60);
            drain_player_energy(g);
        }
    }

    // loc_70CB
    l5.level5_step_timer = sat_dec8(l5.level5_step_timer);
}

}  // namespace pre2
