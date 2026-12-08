// The boss skeleton: FindBossJointOffset, ComputeBossPose, PlaceBossParts (recon c/effects.c,
// MODULE3 cs:93B2..94DB; bosses.md 2.5, 2.6).
#include "core/trap.hpp"
#include "game/boss_internal.hpp"
#include "game/sim.hpp"
#include "game/tables/boss.hpp"

namespace pre2 {
namespace {

// FindBossJointOffset (cs:94DC): the joint of the exact (parent, child) frame pair. The original
// scans without a bound: a missing pair never returns (every pair of the 19 ops is present).
const tables::BossJoint& find_boss_joint_offset(u16 parent_frame, u16 child_frame) {
    for (const tables::BossJoint& j : tables::kBossJointTable) {
        if (j.parent_frame == parent_frame && j.child_frame == child_frame) return j;
    }
    unreachable_quirk("FindBossJointOffset: frame pair not in BossJointTable (endless scan)");
}

// lo_signed: cbw of the joint's X byte, negated when BossMirrored.
u16 lo_signed(const Sim& g, const tables::BossJoint& j) {
    u16 v = sx8(static_cast<u8>(j.dx));
    if (g.st.boss.boss_mirrored != 0) v = neg16(v);
    return v;
}

// hi_signed: cbw of the joint's Y byte.
u16 hi_signed(const tables::BossJoint& j) { return sx8(static_cast<u8>(j.dy)); }

// ComputeBossPose (cs:93F6): P1 from P0, P2..P4 from P1 (joint dx negated when mirrored), the
// 'lowered' adjustment of BossOpByte bit 6, then the mirror bit of every frame toggled.
void compute_boss_pose(Sim& g, const tables::BossOp& op) {
    auto& pose = g.st.boss.boss_pose;

    pose[0].frame = op.frames[0];
    pose[1].frame = op.frames[1];
    const tables::BossJoint& j1 = find_boss_joint_offset(pose[0].frame, op.frames[1]);
    pose[1].x = w16(lo_signed(g, j1) + pose[0].x);
    pose[1].y = w16(hi_signed(j1) + pose[0].y);

    for (unsigned k = 2; k < kBossPoseCount; ++k) {
        pose[k].frame = op.frames[k];
        const tables::BossJoint& j = find_boss_joint_offset(pose[1].frame, op.frames[k]);
        pose[k].x = w16(lo_signed(g, j) + pose[1].x);
        pose[k].y = w16(hi_signed(j) + pose[1].y);
    }

    if (g.st.boss.boss_op_byte & 0x40) {
        pose[1].y = w16(pose[1].y + 2);
        pose[2].y = w16(pose[2].y + 1);
        pose[4].y = w16(pose[4].y + 1);
        pose[3].y = w16(pose[3].y + 1);
    }
    if (g.st.boss.boss_mirrored != 0) {
        // BossPartNFrameHi ^= 80h: the high byte of each frame word.
        for (BossPose& p : pose) p.frame = w16(p.frame ^ kFrameMirror);
    }
}

}  // namespace

namespace boss_detail {

// PlaceBossParts (cs:93B2): op `op` of BossOpTable (A571h + 14h * op).
void place_boss_parts(Sim& g, u8 op) {
    if (op >= tables::kBossOpTable.size()) unreachable_quirk("PlaceBossParts: op past BossOpTable");
    const tables::BossOp& entry = tables::kBossOpTable[op];
    compute_boss_pose(g, entry);
    for (unsigned n = 0; n < kBossPartSlots; ++n) {
        const unsigned slot = kSlotBossPart0 + n;
        const u8 part = entry.slot_part[n];
        if (part == 3) g.st.boss.boss_guard_part_slot = static_cast<u8>(slot);   // A415h
        if (part == 4) g.st.boss.boss_strike_part_slot = static_cast<u8>(slot);  // A41Bh
        if (part == 2) g.st.boss.boss_weak_part_slot = static_cast<u8>(slot);    // A40Fh
        const BossPose& p = g.st.boss.boss_pose[part];
        BossPartSlot& s = g.st.slots.boss_parts[n];
        s.x = p.x;
        s.y = p.y;
        set_slot_frame(g, slot, p.frame);
    }
}

}  // namespace boss_detail
}  // namespace pre2
