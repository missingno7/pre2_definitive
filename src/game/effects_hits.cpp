// Effects: hitboxes and weapon hits (recon c/effects.c TestHitboxOverlap, UpdateFollowerSlots,
// ApplyFollowerHitToObjects, DestroyObjectWithDebris). entities.md 9.
#include "game/effects.hpp"

#include <algorithm>
#include <cstdlib>
#include <optional>

#include "core/trap.hpp"
#include "game/effects_internal.hpp"
#include "game/objects.hpp"
#include "game/original_layout.hpp"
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

// The hitbox of a frame word (FrameWidths / FrameHeights / FrameHotX at frame & 1FFFh): the
// tables, or past them what the original reads there (frame_metrics_as_read).
struct HitMetrics {
    u16 width;    // FrameWidths
    u16 height;   // FrameHeights
    u16 hot_x;    // FrameHotX: the sprite's anchor, in pixels from its left edge
};

HitMetrics frame_hit_metrics(const Sim& g, u16 frame_word) {
    const FrameMetricsAsRead m = frame_metrics_as_read(g, frame_number(frame_word));
    if (!m.size_known) unreachable_quirk("effects: hitbox test on a frame outside the frame tables");
    return {m.width, m.height, m.hot_x};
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
    if (s.last_popup_slot == GameState::kNoPreviousPopup) return std::nullopt;
    return s.last_popup_slot;
}

}  // namespace

// TestHitboxOverlap. Each sprite's box is its frame's width and height, standing on its Y (the
// feet) around its hot spot. Coordinates are 16-bit words compared as signed.
namespace {

Overlap measure_overlap(const Sim& g, unsigned slot_a, unsigned slot_b, Reach reach_mode) {
    const GameState& s = g.st;
    Overlap result;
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
        // If subtracting the height wrapped, low_top would be positive and both feet negative.
        // That case failed the vertical comparison above. The depth here fits the byte height.
        const auto depth = static_cast<u8>(high.y - low_top);
        const bool falling_fast = s.slots.player.vel_y >= kLandingFallSpeed;
        const bool shallow = depth <= low_box.height / 2 && low_slot != kSlotPlayer;
        if (falling_fast || shallow) {
            result.landing = true;
            result.landing_depth = depth;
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

}  // namespace

Overlap test_hitbox_overlap(Sim& g, unsigned slot_a, unsigned slot_b, Reach reach_mode) {
    const Overlap result = measure_overlap(g, slot_a, slot_b, reach_mode);
    g.report(HitboxTested{result.landing, result.landing_depth});
    return result;
}

namespace effects_detail {

// DestroyObjectWithDebris: the score popups (more of them the more often the creature was bounced
// on: KillPopupCounts 1..8), each shown a little lower right of the previous one and with a
// shorter life; the creature is dying; then it bursts into bones, or, for a creature whose spawner
// has the fall flag, it is knocked back and falls.
void kill_creature(Sim& g, unsigned c, unsigned killer_slot) {
    GameState& s = g.st;
    CreatureSlot& creature = creature_at(s, c);
    assets::Spawner& spawner = spawner_of(g.st, c);
    const u16 popup_frame = kFirstScoreFrame + spawner.score_class;
    const unsigned tier = (creature.hit_counter >> 3) & 7;
    if (tier >= tables::kKillPopupCounts.size())
        unreachable_quirk("effects: KillPopupCounts index past the table (hit counter above 2Fh)");
    // The popups appear where the creature is: it moves 9 right and 7 down for each, then back.
    const i16 home_x = creature.x;
    const i16 home_y = creature.y;
    for (u16 remaining = tables::kKillPopupCounts[tier]; remaining != 0; --remaining) {
        const std::optional<unsigned> popup = spawn_score_popup(g, popup_frame, creature_slot_number(c));
        // quirk: with the pool full the original shortens the popup LastDebrisSlot still names,
        // the one spawned last, of this kill or an earlier one (entities.md 9). Unset and full
        // would write an unused word of the original's data: no effect (docs/open-questions.md,
        // unreachable). The widescreen simulation's exhausted popup pool leaves it unset
        // (c/effects.c DestroyObjectWithDebris: no stale reference).
        const std::optional<unsigned> shortened = popup ? popup : stale_popup(s);
        if (shortened) popup_at(s, *shortened).life -= 4 * remaining;
        creature.y += 7;
        creature.x += 9;
    }
    creature.x = home_x;
    creature.y = home_y;
    creature.state = kCreatureDying;

    if (!(spawner.flags & assets::kSpawnerFall)) {
        spawn_effect_burst(g, Burst{creature.x, creature.y, kFrameViewEligible | kBonesFrame}, kBonesSpeedX, kBonesSpeedY, 6);
        return;
    }
    // The knockback: up at 8 times the attack power (at most 25), sideways at half that, away from
    // the killer (the direction it faces).
    start_death_animation(g, c);
    constexpr u8 kClimbBits = assets::kSpawnerClimbing | assets::kSpawnerClimber | assets::kSpawnerTerrain;
    if ((spawner.flags & kClimbBits) != (assets::kSpawnerClimbing | assets::kSpawnerTerrain)) spawner.flags &= ~assets::kSpawnerTerrain;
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
    for (unsigned c = 0; c < pool_count(s, PoolKind::Creature); ++c) {
        CreatureSlot& creature = creature_at(s, c);
        if (creature.is_free()) continue;
        if (creature.state == kCreatureDying) continue;
        if (spawner_of(g.st, c).flags & assets::kSpawnerNoHit) continue;
        if (!test_hitbox_overlap(g, weapon_slot, creature_slot_number(c), Reach::Weapon)) continue;
        creature.request_flash();
        const u8 power = s.game.player_attack_power;
        const u8 hit_points = creature.hit_points;
        creature.hit_points = hit_points - power;   // a byte: wraps when the creature dies
        if (hit_points >= power) {
            creature.x -= creature.vel_x >> 2;
        } else {
            start_sound_effect(g, Sfx::Kill, slot_sound_source(creature, creature_slot_number(c)));
            kill_creature(g, c, weapon_slot);
        }
        free_render_slot(g, weapon_slot);
        return true;
    }
    return false;
}

}  // namespace effects_detail

// Original: UpdateFollowerSlots.
void hit_with_weapons(Sim& g) {
    GameState& s = g.st;
    for (unsigned n = 0; n < kProjectileSlots; ++n) {
        const unsigned slot = kSlotProjectile0 + n;
        if (s.slots.header(slot).is_free()) continue;
        if (!hit_creature_with_weapon(g, slot)) hit_secret_cells(g, slot);
    }
    if (!s.per_life.player.has_glider && !s.slots.overlay.is_free()) {
        const bool hit = hit_creature_with_weapon(g, kSlotOverlay) || hit_secret_cells(g, kSlotOverlay);
        if (hit && s.slots.player.vel_y != 0) s.slots.player.vel_y = kClubBounceSpeed;
    }
}

}  // namespace pre2
