// The tree: the boss of level 5 (bosses.md 3; recon c/objects.c UpdateLevel5Sequence).
//
// The tree is three parts in fixed poses: its foliage (slot 103), branch B (slots 105 and 104) and
// branch A (slots 107 and 106), each branch ending in a knot. Each phase of the fight has one
// target: the foliage in phase 0, branch B in phase 1, branch A in phase 2; five, then seven, then
// seven hits end a phase. Between rests the tree steps through its poses; on every heavy step (a
// step to a pose other than 1) it shakes the screen, pushes the player and drops a leaf on him.
// Branch A throws a player who touches it
// on the frame of any step, and hurts him when he is low; at other times its slot 107 is a bounce
// pad. A wall at the right of the arena hurts.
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

using boss_detail::knock_back_player;
using boss_detail::set_slot_frame;

inline constexpr unsigned kSlotFoliage = kSlotBossPart0;       // 103
inline constexpr unsigned kSlotBranchB2 = kSlotBossPart0 + 1;  // 104
inline constexpr unsigned kSlotBranchB1 = kSlotBossPart0 + 2;  // 105
inline constexpr unsigned kSlotBranchA2 = kSlotBossPart0 + 3;  // 106
inline constexpr unsigned kSlotBranchA1 = kSlotBossPart0 + 4;  // 107

// Level5Phase: the fight's phase; the tree is defeated when it reaches 3.
constexpr u16 kLastPhase = 2;
constexpr u16 kDefeatedPhase = 3;
constexpr u8 kHitsPerLaterPhase = 7;   // the first phase's 5 are set when the fight starts
constexpr u8 kHitRecoilFrames = 6;
constexpr u8 kHitPose = 3;             // the pose of both branches after a hit

constexpr u16 kLeafFrame = 0x01B3;     // +1 drifting right, +2 drifting left
constexpr int kLeafDropHeight = 150;   // above the player
constexpr int kLeafDriftLimit = 32;    // the drift swings between -32 and 31 (1/16 px)
constexpr i16 kLeafGroundY = 2008;     // below this the leaf is gone

constexpr i16 kLowPlayerY = 1979;      // a player below this touching branch A on a heavy step is hurt
constexpr i16 kThrowVelY = -160;       // branch A on a heavy step throws the player up
constexpr i16 kRightWallX = 984;       // the hurting wall at the right of the arena

// The leaves and their mirror render slots 98..102 (the slots the player is tested against).
void update_leaves(Sim& g) {
    for (unsigned n = 0; n < kL5MirrorSlots; ++n) {
        L5Projectile& leaf = g.st.life.l5_projectiles[n];
        const unsigned mirror = kSlotL5Mirror0 + n;
        if (leaf.frame == kSlotFree) continue;
        u16 shown_frame = leaf.frame;
        // quirk: the first test of a new leaf uses the mirror slot's stale position and frame
        // (bosses.md 3.3 step 2).
        if (g.st.per_life.respawn_state == 0 && test_hitbox_overlap(g, kSlotPlayer, mirror)) {
            knock_back_player(g, -128, -128);
            drain_player_energy(g);
            leaf.frame = kSlotFree;
            shown_frame = kSlotFree;
        } else {
            // It falls at its own speed and swings from side to side, tilted the way it drifts.
            leaf.y = wrap16(leaf.y + (leaf.vel_y >> 4));
            leaf.drift = wrap16(leaf.drift + leaf.drift_step);
            if (leaf.drift >= kLeafDriftLimit || leaf.drift < -kLeafDriftLimit) leaf.drift_step = -leaf.drift_step;
            const i16 step_x = leaf.drift >> 4;
            if (step_x != 0) shown_frame = static_cast<u16>(shown_frame + (step_x > 0 ? 1 : 2));
            leaf.x = wrap16(leaf.x + step_x);
            TerrainSlot& m = g.st.slots.terrain[mirror - kSlotTerrain0];
            m.x = leaf.x;
            m.y = leaf.y;
            if (leaf.y > kLeafGroundY) {
                leaf.frame = kSlotFree;
                shown_frame = kSlotFree;
            }
        }
        set_slot_frame(g, mirror, shown_frame);
    }
}

void place_part(Sim& g, unsigned slot, const tables::Level5Pose& pose) {
    SlotHeader& h = g.st.slots.header(slot);
    h.x = pose.x;
    h.y = pose.y;
}

// Branch A's pose row (8-bit row offset in the original).
const std::array<tables::Level5Pose, 2>& branch_a_row(u8 pose) {
    // quirk: row FFh after a phase-2 hit at pose 0 reads the scan-code text (bosses.md 3.3); a
    // second hit on the frame the pose becomes FFh takes it to FEh. Both rows place the parts off
    // the map, out of reach of any weapon, so the pose cannot go lower.
    if (pose == 0xFF) return tables::kLevel5BranchAPoseRowFF;
    if (pose == 0xFE) return tables::kLevel5BranchAPoseRowFE;
    if (pose >= tables::kLevel5PartAPoses.size()) unreachable_quirk("Level5PartAPose outside 0..3, FEh and FFh");
    return tables::kLevel5PartAPoses[pose];
}

// The parts in this frame's poses: branch B until phase 2, branch A always, the foliage in phase 0.
void place_parts(Sim& g) {
    const Level5State& l5 = g.st.level5;
    u16 b1_frame = kSlotFree;
    u16 b2_frame = kSlotFree;
    if (l5.level5_phase < kLastPhase) {
        if (l5.level5_branch_b_pose >= tables::kLevel5PartBPoses.size())
            unreachable_quirk("Level5PartBPose outside 0..3");
        const auto& row = tables::kLevel5PartBPoses[l5.level5_branch_b_pose];
        place_part(g, kSlotBranchB1, row[0]);
        b1_frame = row[0].frame;
        place_part(g, kSlotBranchB2, row[1]);
        b2_frame = row[1].frame;
    }
    set_slot_frame(g, kSlotBranchB1, b1_frame);
    set_slot_frame(g, kSlotBranchB2, b2_frame);

    const auto& a_row = branch_a_row(l5.level5_branch_a_pose);
    place_part(g, kSlotBranchA1, a_row[0]);
    set_slot_frame(g, kSlotBranchA1, a_row[0].frame);
    place_part(g, kSlotBranchA2, a_row[1]);
    set_slot_frame(g, kSlotBranchA2, a_row[1].frame);

    if (l5.level5_foliage_frame >= tables::kLevel5PartCFrames.size()) unreachable_quirk("Level5PartCFrame outside 0..2");
    const tables::Level5Pose& c = tables::kLevel5PartCFrames[l5.level5_foliage_frame];
    place_part(g, kSlotFoliage, c);
    set_slot_frame(g, kSlotFoliage, l5.level5_phase == 0 ? c.frame : kSlotFree);
}

// The pose cycle 0, 1, 2, 0, ...; any other value (the hit pose, a wrapped pose) goes back to 0.
u8 next_in_cycle(u8 pose) { return pose >= 2 ? 0 : static_cast<u8>(pose + 1); }

// A leaf drops from above the player, up to 124 px to either side, at one of four speeds, into
// the first free leaf record (none when all five fall).
void drop_leaf(Sim& g) {
    const PlayerSlot& player = g.st.slots.player;
    for (L5Projectile& leaf : g.st.life.l5_projectiles) {
        if (leaf.frame != kSlotFree) continue;
        leaf.frame = kLeafFrame;
        leaf.y = wrap16(player.y - kLeafDropHeight);
        // One draw sets the side (bit 2), the distance (bits 2..6) and the speed (bits 0..1).
        const u8 r = next_wind_random(g);
        const int distance = r & 0x7C;
        leaf.x = wrap16(player.x + ((r & 4) ? -distance : distance));
        leaf.vel_y = ((r & 3) + 1) * 16;
        leaf.drift = 0;
        leaf.drift_step = 4;
        return;
    }
}

// The pose step: recoil after a hit, a wait, or the next pose. Returns true on the frame of a
// step.
bool step_poses(Sim& g) {
    Level5State& l5 = g.st.level5;
    if (l5.level5_hit_recoil == 1) {
        // The recoil's last frame: branch A goes back a pose (quirk: from pose 0 to 255 in phase 2,
        // which has no hit pose; bosses.md 3.3) and the next step waits 5 frames more.
        l5.level5_branch_b_pose = 2;
        --l5.level5_branch_a_pose;
        l5.level5_step_timer = static_cast<u8>(l5.level5_step_timer + 5);
    }
    if (l5.level5_hit_recoil != 0) {
        --l5.level5_hit_recoil;
        return false;
    }
    if (l5.level5_step_timer != 0) return false;

    l5.level5_branch_b_pose = next_in_cycle(l5.level5_branch_b_pose);
    l5.level5_branch_a_pose = next_in_cycle(l5.level5_branch_a_pose);
    if (l5.level5_branch_a_pose == 1) {
        l5.level5_step_timer = 1;
    } else {
        // A heavy step: the screen shakes, the player is pushed 2 px right and a leaf drops.
        g.st.per_life.shake_magnitude = boss_detail::kStompShake;
        g.st.slots.player.x += 2;
        drop_leaf(g);
        l5.level5_step_timer = 3;
    }
    // quirk: a draw of 0 for the steps left wraps to 255 steps before the next rest (bosses.md 3.3).
    --l5.level5_steps_left;
    if (l5.level5_steps_left == 0) {
        // A rest: 64..184 frames, then up to 120 steps.
        l5.level5_steps_left = static_cast<u8>((next_wind_random(g) & 0x0F) * 8);
        l5.level5_step_timer = static_cast<u8>((next_wind_random(g) & 0x0F) * 8 + 64);
        l5.level5_branch_b_pose = 0;
    }
    return true;
}

// Branch A against the player: on a step frame touching either of its slots throws him up, and
// hurts him (three energy steps) when he is low; otherwise landing on slot 107 bounces him.
void branch_a_contact(Sim& g, bool step_frame) {
    PlayerSlot& player = g.st.slots.player;
    if (step_frame &&
        (test_hitbox_overlap(g, kSlotPlayer, kSlotBranchA1) || test_hitbox_overlap(g, kSlotPlayer, kSlotBranchA2))) {
        if (player.y > kLowPlayerY) {
            knock_back_player(g, -128, kThrowVelY);
            drain_player_energy(g);
            drain_player_energy(g);
            drain_player_energy(g);
        } else {
            player.vel_y = kThrowVelY;
        }
        return;
    }
    if (test_hitbox_overlap(g, kSlotPlayer, kSlotBranchA1) && g.st.scratch.landing_flag != 0) {
        player.vel_y = g.st.input.input_up != 0 ? boss_detail::kHighBounceVelY : boss_detail::kBounceVelY;
    }
}

// The player's weapons (the club, then the thrown weapons) against this phase's target, with
// full-width boxes. Every overlap is one hit: no damage amount, no cooldown.
void check_weapon_hits(Sim& g) {
    Level5State& l5 = g.st.level5;
    const unsigned target = kSlotBossPart0 + 2u * l5.level5_phase;
    auto hits_target = [&](unsigned slot) {
        if (g.st.slots.header(slot).is_free()) return false;
        g.st.scratch.follower_overlap_mode = 1;
        const bool hit = test_hitbox_overlap(g, target, slot);
        g.st.scratch.follower_overlap_mode = 0;
        return hit;
    };
    unsigned weapon = kSlotAttack;
    if (!hits_target(weapon)) {
        unsigned n = 0;
        while (n < kProjectileSlots && !hits_target(kSlotProjectile0 + n)) ++n;
        if (n == kProjectileSlots) return;
        weapon = kSlotProjectile0 + n;
    }

    // The target flashes (in phases 1 and 2 with the slot before it, the other half of its part).
    set_slot_frame(g, target, static_cast<u16>(g.st.slots.header(target).frame ^ kFrameFlash));
    if (l5.level5_phase != 0)
        set_slot_frame(g, target - 1, static_cast<u16>(g.st.slots.header(target - 1).frame ^ kFrameFlash));
    set_slot_frame(g, weapon, kSlotFree);
    l5.level5_hit_recoil = kHitRecoilFrames;
    if (l5.level5_phase < kLastPhase) {
        l5.level5_branch_b_pose = kHitPose;
        l5.level5_branch_a_pose = kHitPose;
    }
    --l5.level5_hits_left;
    if (l5.level5_hits_left != 0) return;
    l5.level5_hits_left = kHitsPerLaterPhase;
    ++l5.level5_phase;
    if (l5.level5_phase != kDefeatedPhase) return;

    // Defeated: the pickups and the lighter, left of the foliage.
    g.st.scratch.effect_origin_x = wrap16(g.st.slots.header(kSlotFoliage).x - 200);
    g.st.scratch.effect_origin_y = g.st.slots.header(kSlotFoliage).y;
    boss_detail::spawn_defeat_pickups(g);
    for (unsigned n = 0; n < kL5MirrorSlots; ++n) set_slot_frame(g, kSlotL5Mirror0 + n, kSlotFree);
    for (unsigned n = 0; n < kBossPartSlots; ++n) set_slot_frame(g, kSlotBossPart0 + n, kSlotFree);
}

}  // namespace

// Original: UpdateLevel5Sequence.
void update_level5_sequence(Sim& g) {
    Level5State& l5 = g.st.level5;
    if (l5.level5_phase > kLastPhase) unreachable_quirk("UpdateLevel5Sequence with Level5Phase > 2");

    boss_detail::set_gauge_sprites(g, 2u * (kLastPhase - l5.level5_phase));   // 4, 2, 0
    update_leaves(g);
    place_parts(g);
    if ((g.st.per_life.sprite_pass_counter & 3) == 0) l5.level5_foliage_frame = next_in_cycle(l5.level5_foliage_frame);
    const bool step_frame = step_poses(g);

    if (g.st.per_life.respawn_state == 0) {
        branch_a_contact(g, step_frame);
        check_weapon_hits(g);
        if (g.st.slots.player.x > kRightWallX) {
            knock_back_player(g, -160, -144);
            drain_player_energy(g);
        }
    }

    if (l5.level5_step_timer != 0) --l5.level5_step_timer;
}

}  // namespace pre2
