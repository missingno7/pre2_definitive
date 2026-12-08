// Effects: hitboxes and weapon hits (recon c/effects.c TestHitboxOverlap, UpdateFollowerSlots,
// ApplyFollowerHitToObjects, DestroyObjectWithDebris). entities.md 9.
#include "game/effects.hpp"

#include "core/trap.hpp"
#include "game/effects_internal.hpp"
#include "game/objects.hpp"
#include "game/sound.hpp"
#include "game/tables/items.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

using namespace effects_detail;

namespace {

struct HitMetrics {
    u16 width;    // FrameWidths
    u16 height;   // FrameHeights
    u16 hot_x;    // FrameHotX
};

// FrameWidths / FrameHeights / FrameHotX at (frame & 1FFFh) * 2 for the frame words a hitbox
// test can see.
HitMetrics frame_hit_metrics(const Sim& g, u16 frame_word) {
    const u16 i = frame_word & kFrameNumberMask;
    if (i < tables::kFrameCount) {
        const tables::FrameMetrics& m = tables::kFrameMetrics[i];
        return {m.width, m.height, m.hot_x};
    }
    if (i == 0x1FFF) {
        // quirk: a freed slot (frame word FFFFh) reads 3FFEh bytes past the tables (bosses.md 3.3):
        // width/height from the " EXPERT " text, hot_x from the decoded ALLFONTS.SQZ.
        const auto& raw = g.game_assets().font.raw;
        if (raw.size() <= tables::kFrameHotXAtIndex1FFFFontSheetOffset)
            unreachable_quirk("effects: ALLFONTS.SQZ shorter than the frame-1FFFh hot_x read");
        return {tables::kFrameWidthAtIndex1FFF, tables::kFrameHeightAtIndex1FFF,
                raw[tables::kFrameHotXAtIndex1FFFFontSheetOffset]};
    }
    if (i == 0x1651) {
        // quirk: the player frame of the PlayerAnimPtr 0000h step (STATE_MAP open question 1)
        // reads the level template (DATA 9203h): width +0C2Fh, height +0C30h, hot_x +0FC9h,
        // i.e. cell-change record 51 bytes +1 / +2 and the low byte of terrain record 2's Y.
        const assets::LevelBlock& t = g.st.level.block_template;
        return {t.cell_changes[51].saved_tile, t.cell_changes[51].timer_flags, lo8(t.terrain_entities[2].y)};
    }
    unreachable_quirk("effects: hitbox test on a frame outside the frame tables");
}

}  // namespace

// TestHitboxOverlap (cs:8D7B).
bool test_hitbox_overlap(Sim& g, unsigned slot_a, unsigned slot_b) {
    GameState& s = g.st;
    s.scratch.landing_flag = 0;
    const SlotHeader& a = s.slots.header(slot_a);
    const SlotHeader& b = s.slots.header(slot_b);
    if (abs16(static_cast<u16>(a.x - b.x)) >= 0x40) return false;
    if (abs16(static_cast<u16>(a.y - b.y)) >= 0x46) return false;

    // The record with the greater Y (signed) is the lower one; it supplies the height.
    unsigned upper_s = slot_a;
    unsigned lower_d = slot_b;
    u16 ys = a.y;
    u16 yd = b.y;
    u16 fbx = a.frame;
    if (s16(ys) < s16(yd)) {
        fbx = b.frame;
        ys = b.y;
        yd = a.y;
        upper_s = slot_b;
        lower_d = slot_a;
    }
    const u16 h = frame_hit_metrics(g, fbx).height;
    const u16 top = static_cast<u16>(ys - h);
    if (s16(top) >= s16(yd)) return false;

    if (s.scratch.follower_overlap_mode == 0) {
        const u16 depth = static_cast<u16>(yd - top);
        bool land = false;
        if (s16(s.slots.player.vel_y) >= 0x80) land = true;
        else if (depth <= static_cast<u16>(h >> 1) && upper_s != kSlotPlayer) land = true;
        if (land) {
            s.scratch.landing_flag = static_cast<u8>(s.scratch.landing_flag + 1);
            // LandingDepth is a word (A331h..A332h); the depth is at most the frame height.
            if (depth > 0xFF) unreachable_quirk("effects: landing depth above FFh (coordinates near 8000h)");
            s.scratch.landing_depth = lo8(depth);
        }
    }

    const SlotHeader& hs = s.slots.header(upper_s);
    const SlotHeader& hd = s.slots.header(lower_d);
    const HitMetrics ms = frame_hit_metrics(g, hs.frame);
    const HitMetrics md = frame_hit_metrics(g, hd.frame);
    u16 sx = static_cast<u16>(hs.x - ms.hot_x);
    u16 dxx = static_cast<u16>(hd.x - md.hot_x);
    u16 wd = md.width;
    if (s16(dxx) >= s16(sx)) {   // the smaller left edge supplies the width
        const u16 t = dxx;
        dxx = sx;
        sx = t;
        wd = ms.width;
    }
    u16 w = wd;
    if (s.scratch.follower_overlap_mode == 0) w = sar16(w, 1);
    dxx = static_cast<u16>(dxx + w);
    if (s16(dxx) <= s16(sx)) return false;
    return true;
}

namespace effects_detail {

// DestroyObjectWithDebris (cs:8C72): KillPopupCounts[(+10h >> 3) & 7] score pop-ups placed at
// (X + 9i, Y + 7i), each shortened through LastDebrisSlot; state FFh; then a 6-particle burst
// (owner flag 01h clear) or the knockback.
void destroy_object_with_debris(Sim& g, unsigned c, unsigned hitter) {
    GameState& s = g.st;
    ChildSlot& ch = child_at(s, c);
    assets::Entity& owner = owner_of(g, c);
    const u16 ax = static_cast<u16>(sx8(owner.score_class) + 0x4A);
    const unsigned k = (ch.hit_counter >> 3) & 7;
    if (k >= tables::kKillPopupCounts.size())
        unreachable_quirk("effects: KillPopupCounts index past the table (hit counter above 2Fh)");
    u16 dx = tables::kKillPopupCounts[k];
    const u16 ox = ch.x;
    const u16 oy = ch.y;
    do {
        spawn_debris_element(g, ax, child_render_slot(c));
        const u8 lds = s.scratch.last_debris_slot;
        // quirk: with the pool full this is the previous pop-up (entities.md 9). Unset and full
        // writes ds:000Ch (unused DATA): no effect (STATE_MAP open question 7, unreachable).
        // The widescreen simulation's exhausted pop-up pool leaves it unset (c/effects.c
        // DestroyObjectWithDebris: no stale pointer).
        if (lds != Scratch::kLastDebrisUnset) {
            PopupSlot& p = popup_at(s, lds);
            p.life = static_cast<u16>(p.life - static_cast<u16>(dx << 2));
        }
        ch.y = static_cast<u16>(ch.y + 7);
        ch.x = static_cast<u16>(ch.x + 9);
        dx = static_cast<u16>(dx - 1);
    } while (dx != 0);
    ch.x = ox;
    ch.y = oy;
    ch.state = kChildDying;

    if (!(owner.flags & assets::kEntFall)) {
        s.scratch.effect_origin_x = ch.x;
        s.scratch.effect_origin_y = ch.y;
        s.scratch.effect_frame = 0x2046;
        spawn_effect_burst(g, 0x30, 0xFF80, 6);
        return;
    }
    // loc_8CE1: knockback
    skip_script_to_marker(g, c);
    const u8 b4 = owner.flags;
    if ((b4 & 0xC8) != 0x88) owner.flags = static_cast<u8>(b4 & 0xF7);
    u16 pa = s.game.player_attack_power;
    if (pa > 0x19) pa = 0x19;
    const u16 v = static_cast<u16>(neg16(pa) << 3);
    ch.vel_y = v;
    u16 half = sar16(v, 1);
    if (!(s.slots.header(hitter).flags() & kFlagsMirror)) half = neg16(half);
    ch.vel_x = half;
}

// ApplyFollowerHitToObjects (cs:8C21): the first live, contactable child (state != FFh, owner
// flag 10h clear) that overlaps takes PlayerAttackPower; the follower is freed.
bool apply_follower_hit_to_objects(Sim& g, unsigned slot) {
    GameState& s = g.st;
    // c/effects.c ApplyFollowerHitToObjects: the child pool's current capacity (12 classic).
    for (unsigned c = 0; c < pool_count(s, PoolKind::Child); ++c) {
        ChildSlot& ch = child_at(s, c);
        if (ch.frame == kSlotFree) continue;
        if (ch.state == kChildDying) continue;
        if (owner_of(g, c).flags & assets::kEntNoHit) continue;
        if (!test_hitbox_overlap(g, slot, child_render_slot(c))) continue;
        ch.set_flags(static_cast<u8>(ch.flags() | kFlagsFlash));
        const u8 pa = s.game.player_attack_power;
        const u8 hp = ch.hit_points;
        ch.hit_points = static_cast<u8>(hp - pa);
        if (hp >= pa) {   // no borrow: knock back by vel/4
            ch.x = static_cast<u16>(ch.x - sar16(ch.vel_x, 2));
        } else {
            start_sound_effect(g, 2, record_source(ch, child_render_slot(c)));
            destroy_object_with_debris(g, c, slot);
        }
        free_render_slot(g, slot);
        return true;
    }
    return false;
}

}  // namespace effects_detail

// UpdateFollowerSlots (cs:88D7).
void update_follower_slots(Sim& g) {
    GameState& s = g.st;
    s.scratch.follower_overlap_mode = 1;
    for (unsigned n = 0; n < kProjectileSlots; ++n) {
        const unsigned slot = kSlotProjectile0 + n;
        if (s.slots.header(slot).frame == kSlotFree) continue;
        if (!apply_follower_hit_to_objects(g, slot)) trigger_cell_change_group(g, slot);
    }
    if (s.per_life.player_alt_mode_flag == 0) {
        if (s.slots.attack.frame != kSlotFree) {
            bool bump = apply_follower_hit_to_objects(g, kSlotAttack);
            if (!bump) bump = trigger_cell_change_group(g, kSlotAttack);
            if (bump && s.slots.player.vel_y != 0) s.slots.player.vel_y = 0xFFB0;
        }
    }
    s.scratch.follower_overlap_mode = 0;
}

}  // namespace pre2
