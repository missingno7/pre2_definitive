// The gorilla's skeleton (bosses.md 2.5, 2.6; recon c/effects.c FindBossJointOffset,
// ComputeBossPose, PlaceBossParts).
//
// Five parts: the anchor (at the gorilla's position, its feet), the body attached to the
// anchor, and the head, the guard arm and the strike arm attached to the body. An animation op
// names a frame for each part; the joint table gives each (parent frame, child frame) pair its
// offset.
#include "core/trap.hpp"
#include "game/boss_internal.hpp"
#include "game/sim.hpp"
#include "game/tables/boss.hpp"

namespace pre2 {
namespace {

// The parts, as indexed in BossWorkspace::boss_pose and tables::BossOp (P0..P4).
constexpr unsigned kAnchor = static_cast<unsigned>(boss_detail::GorillaPart::Anchor);
constexpr unsigned kBody = static_cast<unsigned>(boss_detail::GorillaPart::Body);
constexpr unsigned kHead = static_cast<unsigned>(boss_detail::GorillaPart::Head);
constexpr unsigned kGuardArm = static_cast<unsigned>(boss_detail::GorillaPart::GuardArm);
constexpr unsigned kStrikeArm = static_cast<unsigned>(boss_detail::GorillaPart::StrikeArm);

// The joint of the exact (parent, child) frame pair, mirror bits included (Original:
// FindBossJointOffset). The original scans without a bound: a missing pair never returns (every
// pair of the 19 ops is present).
const tables::BossJoint& find_joint(u16 parent_frame, u16 child_frame) {
    for (const tables::BossJoint& j : tables::kBossJointTable) {
        if (j.parent_frame == parent_frame && j.child_frame == child_frame) return j;
    }
    unreachable_quirk("FindBossJointOffset: frame pair not in BossJointTable (endless scan)");
}

// Places `child` (its frame already set) on `parent`; the X offset is mirrored with the gorilla.
void attach(BossPose& child, const BossPose& parent, bool mirrored) {
    const tables::BossJoint& joint = find_joint(parent.frame, child.frame);
    const int offset_x = mirrored ? -joint.dx : joint.dx;
    child.x = wrap16(parent.x + offset_x);
    child.y = wrap16(parent.y + joint.dy);
}

// The five parts of `op` from the anchor's position (Original: ComputeBossPose).
std::array<BossPose, kBossPoseCount> compute_pose(const tables::BossOp& op, i16 anchor_x, i16 anchor_y,
                                                  bool mirrored, bool lowered) {
    std::array<BossPose, kBossPoseCount> pose{};
    pose[kAnchor].x = anchor_x;
    pose[kAnchor].y = anchor_y;

    pose[kAnchor].frame = op.frames[kAnchor];
    pose[kBody].frame = op.frames[kBody];
    attach(pose[kBody], pose[kAnchor], mirrored);
    for (unsigned part = kHead; part < kBossPoseCount; ++part) {
        pose[part].frame = op.frames[part];
        attach(pose[part], pose[kBody], mirrored);
    }

    // The lowered variant: the body 2 px lower, the parts on it 1 px (they were placed
    // from it before it moved).
    if (lowered) {
        pose[kBody].y += 2;
        for (unsigned part = kHead; part < kBossPoseCount; ++part) ++pose[part].y;
    }
    // Mirrored (the player is to the right): every frame's mirror bit toggles, so the table's
    // pre-mirrored frames turn the other way.
    if (mirrored) {
        for (BossPose& p : pose) p.frame = mirror_flipped(p.frame);
    }
    return pose;
}

}  // namespace

namespace boss_detail {

std::array<BossPose, kBossPoseCount> compute_gorilla_pose(u8 op, i16 anchor_x, i16 anchor_y,
                                                         bool mirrored, bool lowered) {
    if (op >= tables::kBossOpTable.size()) unreachable_quirk("PlaceBossParts: op past BossOpTable");
    return compute_pose(tables::kBossOpTable[op], anchor_x, anchor_y, mirrored, lowered);
}

void place_boss_parts(Sim& g, u8 op) {
    BossWorkspace& w = g.st.boss;
    w.boss_pose = compute_gorilla_pose(op, w.boss_pose[kAnchor].x, w.boss_pose[kAnchor].y,
                                      w.boss_mirrored, (w.boss_op_byte & kLoweredPose) != 0);
    const tables::BossOp& entry = tables::kBossOpTable[op];
    for (unsigned n = 0; n < kBossPartSlots; ++n) {
        const unsigned slot = kSlotBossPart0 + n;
        const unsigned part = entry.slot_part[n];
        if (part == kGuardArm) w.boss_guard_arm_slot = static_cast<u8>(slot);
        if (part == kStrikeArm) w.boss_strike_arm_slot = static_cast<u8>(slot);
        if (part == kHead) w.boss_head_slot = static_cast<u8>(slot);
        const BossPose& p = w.boss_pose[part];
        BossPartSlot& s = g.st.slots.boss_parts[n];
        s.x = p.x;
        s.y = p.y;
        set_slot_frame(g, slot, p.frame);
    }
}

}  // namespace boss_detail
}  // namespace pre2
