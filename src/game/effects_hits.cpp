// Effects: hitboxes and weapon hits (recon c/effects.c TestHitboxOverlap, UpdateFollowerSlots,
// ApplyFollowerHitToObjects, DestroyObjectWithDebris). entities.md 9.
#include "game/effects.hpp"

#include <algorithm>
#include <cstdlib>
#include <optional>

#include "core/trap.hpp"
#include "game/effects_internal.hpp"
#include "game/objects.hpp"
#include "game/sound.hpp"
#include "game/tables/items.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

using namespace effects_detail;

namespace {

inline constexpr int kHitboxReachX = 64;   // sprites further apart never touch (quick rejects)
inline constexpr int kHitboxReachY = 70;
inline constexpr i16 kLandingFallSpeed = 128;   // a player falling this fast lands on what it touches
inline constexpr u16 kMaxKnockbackPower = 25;
inline constexpr i16 kClubBounceSpeed = -80;    // the player's rebound when the club hits something

struct HitMetrics {
    u16 width;    // FrameWidths
    u16 height;   // FrameHeights
    u16 hot_x;    // FrameHotX: the sprite's anchor, in pixels from its left edge
};

// The hitbox of a frame word (FrameWidths / FrameHeights / FrameHotX at frame & 0x1FFF) for the
// frame words a hitbox test can see.
HitMetrics frame_hit_metrics(const Sim& g, u16 frame_word) {
    const u16 i = frame_number(frame_word);
    if (i < tables::kFrameCount) {
        const tables::FrameMetrics& m = tables::kFrameMetrics[i];
        return {m.width, m.height, m.hot_x};
    }
    if (i == 0x1FFF) {
        // quirk: a freed slot (frame word 0xFFFF) reads far past the tables (bosses.md 3.3):
        // width/height from the " EXPERT " text, hot_x from the decoded ALLFONTS.SQZ.
        const auto& raw = g.game_assets().font.raw;
        if (raw.size() <= tables::kFrameHotXAtIndex1FFFFontSheetOffset)
            unreachable_quirk("effects: ALLFONTS.SQZ shorter than the frame-0x1FFF hot_x read");
        return {tables::kFrameWidthAtIndex1FFF, tables::kFrameHeightAtIndex1FFF,
                raw[tables::kFrameHotXAtIndex1FFFFontSheetOffset]};
    }
    if (i == 0x1651) {
        // quirk: the player frame of the PlayerAnimPtr 0x0000 step (STATE_MAP open question 1)
        // reads the level template: width and height from secret cell 51's saved tile and
        // counter, hot_x from the low byte of platform 2's Y.
        const assets::LevelBlock& t = g.st.level.block_template;
        return {t.cell_changes[51].saved_tile, t.cell_changes[51].timer_flags, lo8(as_unsigned(t.terrain_entities[2].y))};
    }
    unreachable_quirk("effects: hitbox test on a frame outside the frame tables");
}

// The distance of two coordinates; the difference wraps at 16 bits.
int distance(i16 a, i16 b) { return std::abs(wrap16(a - b)); }

constexpr bool all_nonzero(const auto& table) {
    return std::all_of(table.begin(), table.end(), [](auto v) { return v != 0; });
}
static_assert(all_nonzero(tables::kKillPopupCounts), "kill_creature: a popup count of 0 would wrap");

// The popup LastDebrisSlot still names after a spawn found the pool full: the last one spawned
// (classic; it may have been freed since), or none (never set, or the widescreen simulation).
std::optional<unsigned> stale_popup(const GameState& s) {
    if (s.scratch.last_popup_slot == Scratch::kLastPopupUnset) return std::nullopt;
    return s.scratch.last_popup_slot;
}

}  // namespace

// TestHitboxOverlap. Each sprite's box is its frame's width and height, standing on its Y (the
// feet) around its hot spot. Coordinates are 16-bit words compared as signed.
Overlap test_hitbox_overlap(Sim& g, unsigned slot_a, unsigned slot_b, Reach reach_mode) {
    GameState& s = g.st;
    Overlap result;
    s.scratch.landing_flag = 0;   // LandingFlag / LandingDepth: observed by the trace
    const SlotHeader& a = s.slots.header(slot_a);
    const SlotHeader& b = s.slots.header(slot_b);
    if (distance(a.x, b.x) >= kHitboxReachX) return result;
    if (distance(a.y, b.y) >= kHitboxReachY) return result;

    // Vertically: the sprite with the lower feet (greater Y; `a` on a tie) must reach above the
    // other one's feet.
    const bool a_is_low = a.y >= b.y;
    const unsigned low_slot = a_is_low ? slot_a : slot_b;
    const SlotHeader& low = a_is_low ? a : b;
    const SlotHeader& high = a_is_low ? b : a;
    const HitMetrics low_box = frame_hit_metrics(g, low.frame);
    const i16 low_top = wrap16(low.y - low_box.height);
    if (low_top >= high.y) return result;

    // A body contact (not a weapon) also tells whether the upper sprite lands on the lower one:
    // when the player falls fast, or when the upper sprite reaches at most half the lower one's
    // height into it and the player is not the lower one.
    if (reach_mode == Reach::Body) {
        const u16 depth = as_unsigned(wrap16(high.y - low_top));   // compared unsigned
        const bool falling_fast = s.slots.player.vel_y >= kLandingFallSpeed;
        const bool shallow = depth <= low_box.height / 2 && low_slot != kSlotPlayer;
        if (falling_fast || shallow) {
            // LandingDepth is a word in the original; the depth is at most the frame height.
            if (depth > 0xFF) unreachable_quirk("effects: landing depth above FFh (coordinates near 0x8000)");
            result.landing = true;
            result.landing_depth = static_cast<u8>(depth);
            s.scratch.landing_flag = 1;
            s.scratch.landing_depth = result.landing_depth;
        }
    }

    // Horizontally: the sprite whose box starts further left (the low one on a tie) must reach
    // past the other's left edge, with half its width for a body contact, all of it for a weapon.
    const HitMetrics high_box = frame_hit_metrics(g, high.frame);
    const i16 low_left = low.x - low_box.hot_x;
    const i16 high_left = high.x - high_box.hot_x;
    const bool low_is_left = high_left >= low_left;
    const i16 left = low_is_left ? low_left : high_left;
    const i16 right = low_is_left ? high_left : low_left;
    i16 reach = low_is_left ? low_box.width : high_box.width;
    if (reach_mode == Reach::Body) reach >>= 1;
    const i16 left_end = left + reach;
    result.touching = left_end > right;
    return result;
}

namespace effects_detail {

// DestroyObjectWithDebris: the score popups (more of them the more often the creature was bounced
// on: KillPopupCounts 1..8), each shown a little lower right of the previous one and with a
// shorter life; the creature is dying; then it bursts into bones, or, for a creature whose spawner
// has the fall flag, it is knocked back and falls.
void kill_creature(Sim& g, unsigned c, unsigned killer_slot) {
    GameState& s = g.st;
    ChildSlot& creature = child_at(s, c);
    assets::Entity& spawner = spawner_of(g.st, c);
    const u16 popup_frame = kFirstScoreFrame + spawner.score_class;
    const unsigned tier = (creature.hit_counter >> 3) & 7;
    if (tier >= tables::kKillPopupCounts.size())
        unreachable_quirk("effects: KillPopupCounts index past the table (hit counter above 2Fh)");
    // The popups appear where the creature is: it moves 9 right and 7 down for each, then back.
    const i16 home_x = creature.x;
    const i16 home_y = creature.y;
    for (u16 remaining = tables::kKillPopupCounts[tier]; remaining != 0; --remaining) {
        const std::optional<unsigned> popup = spawn_score_popup(g, popup_frame, child_slot_number(c));
        // quirk: with the pool full the original shortens the popup LastDebrisSlot still names,
        // the one spawned last, of this kill or an earlier one (entities.md 9). Unset and full
        // would write an unused word of the original's data: no effect (STATE_MAP open question 7,
        // unreachable). The widescreen simulation's exhausted popup pool leaves it unset
        // (c/effects.c DestroyObjectWithDebris: no stale reference).
        const std::optional<unsigned> shortened = popup ? popup : stale_popup(s);
        if (shortened) popup_at(s, *shortened).life -= 4 * remaining;
        creature.y += 7;
        creature.x += 9;
    }
    creature.x = home_x;
    creature.y = home_y;
    creature.state = kChildDying;

    if (!(spawner.flags & assets::kEntFall)) {
        spawn_effect_burst(g, Burst{creature.x, creature.y, kBonesBurstFrame}, 48, -128, 6);
        return;
    }
    // The knockback: up at 8 times the attack power (at most 25), sideways at half that, away from
    // the killer (the direction it faces).
    skip_script_to_marker(g, c);
    constexpr u8 kClimbBits = assets::kEntClimbing | assets::kEntClimber | assets::kEntTerrain;
    if ((spawner.flags & kClimbBits) != (assets::kEntClimbing | assets::kEntTerrain)) spawner.flags &= ~assets::kEntTerrain;
    const u16 power = std::min<u16>(s.game.player_attack_power, kMaxKnockbackPower);
    const i16 speed_y = -power * 8;
    creature.vel_y = speed_y;
    const bool killer_faces_left = s.slots.header(killer_slot).mirrored();
    const i16 sideways = speed_y >> 1;
    creature.vel_x = killer_faces_left ? sideways : -sideways;
}

// ApplyFollowerHitToObjects (with weapon hitboxes): the first creature (in pool order) that is alive, can be hit
// (spawner flag 10h clear) and touches the weapon takes the attack power off its hit points; one
// that survives is pushed back against its motion, one that does not dies. Either way the weapon
// is spent.
bool hit_creature_with_weapon(Sim& g, unsigned weapon_slot) {
    GameState& s = g.st;
    // c/effects.c ApplyFollowerHitToObjects: the creature pool's current capacity (12 classic).
    for (unsigned c = 0; c < pool_count(s, PoolKind::Child); ++c) {
        ChildSlot& creature = child_at(s, c);
        if (creature.is_free()) continue;
        if (creature.state == kChildDying) continue;
        if (spawner_of(g.st, c).flags & assets::kEntNoHit) continue;
        if (!test_hitbox_overlap(g, weapon_slot, child_slot_number(c), Reach::Weapon)) continue;
        creature.request_flash();
        const u8 power = s.game.player_attack_power;
        const u8 hit_points = creature.hit_points;
        creature.hit_points = hit_points - power;   // a byte: wraps when the creature dies
        if (hit_points >= power) {
            creature.x -= creature.vel_x >> 2;
        } else {
            start_sound_effect(g, Sfx::Kill, slot_sound_source(creature, child_slot_number(c)));
            kill_creature(g, c, weapon_slot);
        }
        free_render_slot(g, weapon_slot);
        return true;
    }
    return false;
}

}  // namespace effects_detail

// UpdateFollowerSlots.
void update_follower_slots(Sim& g) {
    GameState& s = g.st;
    for (unsigned n = 0; n < kProjectileSlots; ++n) {
        const unsigned slot = kSlotProjectile0 + n;
        if (s.slots.header(slot).is_free()) continue;
        if (!hit_creature_with_weapon(g, slot)) hit_secret_cells(g, slot);
    }
    if (s.per_life.has_glider == 0 && !s.slots.attack.is_free()) {
        const bool hit = hit_creature_with_weapon(g, kSlotAttack) || hit_secret_cells(g, kSlotAttack);
        if (hit && s.slots.player.vel_y != 0) s.slots.player.vel_y = kClubBounceSpeed;
    }
}

}  // namespace pre2
