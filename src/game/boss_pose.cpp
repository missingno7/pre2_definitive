// The gorilla's skeleton (bosses.md 2.5, 2.6; recon c/effects.c FindBossJointOffset,
// ComputeBossPose, PlaceBossParts).
//
// Five parts: the anchor (at the gorilla's position, its feet), the middle part attached to the
// anchor, and the weak, guard and strike parts attached to the middle part. An animation op
// names a frame for each part; the joint table gives each (parent frame, child frame) pair its
// offset.
#include "core/trap.hpp"
#include "game/boss_internal.hpp"
#include "game/sim.hpp"
#include "game/tables/boss.hpp"

namespace pre2 {
namespace {

// The parts, as indexed in BossWorkspace::boss_pose and tables::BossOp (P0..P4).
enum BossPart : unsigned {
    kAnchor = 0,
    kMiddlePart = 1,   // P1, the part the other three hang from (name to confirm)
    kWeakPart = 2,     // the only part a weapon can hurt; a bounce pad for the player
    kGuardPart = 3,    // destroys weapons while raised; hurts the player
    kStrikePart = 4,   // hurts the player
};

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
    child.x = static_cast<u16>(parent.x + offset_x);
    child.y = static_cast<u16>(parent.y + joint.dy);
}

// The five parts of `op` from the anchor's position (Original: ComputeBossPose).
void compute_pose(Sim& g, const tables::BossOp& op) {
    auto& pose = g.st.boss.boss_pose;
    const bool mirrored = g.st.boss.boss_mirrored != 0;

    pose[kAnchor].frame = op.frames[kAnchor];
    pose[kMiddlePart].frame = op.frames[kMiddlePart];
    attach(pose[kMiddlePart], pose[kAnchor], mirrored);
    for (unsigned part = kWeakPart; part < kBossPoseCount; ++part) {
        pose[part].frame = op.frames[part];
        attach(pose[part], pose[kMiddlePart], mirrored);
    }

    // The lowered variant: the middle part 2 px lower, the parts on it 1 px (they were placed
    // from it before it moved).
    if (g.st.boss.boss_op_byte & boss_detail::kLoweredPose) {
        pose[kMiddlePart].y = static_cast<u16>(pose[kMiddlePart].y + 2);
        for (unsigned part = kWeakPart; part < kBossPoseCount; ++part)
            pose[part].y = static_cast<u16>(pose[part].y + 1);
    }
    // Mirrored (the player is to the right): every frame's mirror bit toggles, so the table's
    // pre-mirrored frames turn the other way.
    if (mirrored) {
        for (BossPose& p : pose) p.frame = static_cast<u16>(p.frame ^ kFrameMirror);
    }
}

}  // namespace

namespace boss_detail {

void place_boss_parts(Sim& g, u8 op) {
    if (op >= tables::kBossOpTable.size()) unreachable_quirk("PlaceBossParts: op past BossOpTable");
    const tables::BossOp& entry = tables::kBossOpTable[op];
    compute_pose(g, entry);
    BossWorkspace& w = g.st.boss;
    for (unsigned n = 0; n < kBossPartSlots; ++n) {
        const unsigned slot = kSlotBossPart0 + n;
        const unsigned part = entry.slot_part[n];
        if (part == kGuardPart) w.boss_guard_part_slot = static_cast<u8>(slot);
        if (part == kStrikePart) w.boss_strike_part_slot = static_cast<u8>(slot);
        if (part == kWeakPart) w.boss_weak_part_slot = static_cast<u8>(slot);
        const BossPose& p = w.boss_pose[part];
        BossPartSlot& s = g.st.slots.boss_parts[n];
        s.x = p.x;
        s.y = p.y;
        set_slot_frame(g, slot, p.frame);
    }
}

}  // namespace boss_detail
}  // namespace pre2
