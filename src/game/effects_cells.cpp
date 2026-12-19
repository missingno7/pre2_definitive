// Effects: secret cells (recon c/effects.c TriggerCellChangeGroup, TickCellChangeTimer,
// ApplyCellChangeRecord and its shared tails, SetEffectOriginFromRecord; triggers.md 4).
//
// A secret cell is a map cell drawn with a camouflage tile; the level keeps the real tile in its
// record (assets::CellChange). A weapon that strikes it advances the record's counter, which also
// says what kind of secret it is:
//   80h..FFh  treasure: each hit counts down; the hit that brings it below 80h drops a bonus
//             and opens the cell;
//   41h..7Fh  a breakable wall: rubble on each hit, the counter goes down to 40h;
//   40h       a breakable wall's last hit: rubble, then pieces thrown toward the attacker; it opens;
//   00h..3Fh  a plain secret: each hit throws one random pickup toward the attacker and counts
//             down; it opens at the hit that finds the counter at 0.
// When a cell opens, every secret cell connected to it (8-neighbourhood) opens too.
#include "game/effects.hpp"

#include <array>
#include <cstddef>
#include <cstdlib>

#include "core/trap.hpp"
#include "game/effects_internal.hpp"
#include "game/player.hpp"
#include "game/present.hpp"
#include "game/random.hpp"

namespace pre2 {

using namespace effects_detail;

namespace {

using assets::CellChange;

inline constexpr u8 kTreasure = 0x80;          // counter bit: a treasure cell
inline constexpr u8 kBreakable = 0x40;         // counter bit (without 80h): a breakable wall
inline constexpr u8 kWallLastHit = kBreakable; // a wall's counter at its last hit
inline constexpr u16 kTreasureFrameBase = 0x6E;   // the treasure bonus: frames 6Fh..75h
inline constexpr int kTreasureDropHeight = 112;   // pixels above the cell's top
inline constexpr unsigned kHitRateLimit = 6;      // frames between two counted hits on non-treasure cells
inline constexpr unsigned kHitReach = 16;         // pixels between the weapon's top and the cell's top

u16 cell_column(u16 cell) { return cell & 0xFF; }
u16 cell_row(u16 cell) { return cell >> 8; }

// The distance of two map columns (or rows) taken modulo 256 as a signed byte: column 0 and
// column 255 are neighbours (triggers.md 4: an 8-bit difference).
int wrapped_distance(int a, int b) {
    const i8 d = static_cast<i8>(a - b);
    return d < 0 ? -d : d;
}

// SetEffectOriginFromRecord: a secret's bursts start at the top-left pixel of its cell.
Burst burst_at_cell(const CellChange& secret, u16 frame) {
    return Burst{static_cast<i16>(cell_column(secret.cell) * 16), static_cast<i16>(cell_row(secret.cell) * 16), frame};
}

// Opens the secret: its real tile goes back into the map and the record is used up. A cell inside
// the view is repainted at once.
void open_secret(Sim& g, CellChange& secret) {
    GameState& s = g.st;
    ++s.level.secret_cells_revealed;
    const u16 cell = secret.cell;
    secret.cell = assets::kCellConsumed;
    const u8 tile = secret.saved_tile;
    s.level.map[cell] = tile;
    const unsigned col = cell_column(cell);
    const unsigned row = cell_row(cell);
    const unsigned cam_col = s.camera.camera_col & 0xFF;   // the camera's column and row as bytes
    const unsigned cam_row = s.camera.camera_row & 0xFF;
    // c/effects.c cell_change_apply (variant): the view's columns and summary rows.
    if (col < cam_col || col - cam_col >= s.view.geo.cols) return;
    if (row < cam_row || row - cam_row >= s.view.geo.summary_rows) return;
    // The ring models the original 20x12 window: the widescreen simulation paints only its cells
    // (presentation bookkeeping; the wide view is drawn from the map).
    if (col - cam_col < 20 && row - cam_row < 12) blit_tile_to_ring(g, tile, cell);
    s.present.animated_tiles_in_view = 1;
    s.present.overlay_tiles_in_view = 1;
    s.present.request_full_redraw();
}

// The rubble of a breakable wall: brown chips in the night forest, grey chips in the snow level
// and the ice cave, else yellow stars.
u16 rubble_frame(const Sim& g) {
    const u8 level = g.st.game.current_level;
    if (level == kLevelNightForest) return kBrownChipFrame;
    if (level == kLevelSnow || level == kLevelIceCave) return kGreyChipFrame;
    return kYellowStarFrame;
}

// One hit off the counter; the secret opens when the counter was already 0 (the byte wraps to
// FFh, which no later hit reads: the record is used up).
bool count_hit(Sim& g, CellChange& secret) {
    const u8 before = secret.timer_flags;
    secret.timer_flags = before - 1;
    if (before == 0) {
        open_secret(g, secret);
        return true;
    }
    return false;
}

// Throws `count` particles of `frame` back toward the attacker, then counts the hit. The attacker
// faces left when its reference is negative: the player's facing for the club (slot 0), the
// projectile's horizontal speed for a thrown weapon.
bool throw_at_attacker(Sim& g, CellChange& secret, unsigned weapon_slot, u16 frame, u16 count) {
    GameState& s = g.st;
    bool facing_left;
    if (weapon_slot >= kSlotPlayer) {
        if (weapon_slot < kSlotProjectile0 || weapon_slot >= kSlotDust0)
            unreachable_quirk("effects: secret cell hit from a slot that is not a weapon");
        facing_left = s.slots.projectiles[weapon_slot - kSlotProjectile0].vel_x < 0;
    } else {
        facing_left = s.slots.player.facing < 0;
    }
    spawn_effect_burst(g, burst_at_cell(secret, frame), facing_left ? 48 : -48, -112, count);
    return count_hit(g, secret);
}

// TickCellChangeTimer: a weapon strikes `secret`. True when the secret is due: then it and the
// secret cells connected to it open. A treasure still counting reports due without opening
// itself (only its neighbours would open; no shipped level has a treasure with neighbours).
bool strike_secret(Sim& g, CellChange& secret, unsigned weapon_slot) {
    GameState& s = g.st;
    const u16 cell = secret.cell;
    emit_dust_at(g, cell_column(cell) * 16 + 8, cell_row(cell) * 16 + 12);   // the hit spark

    if (secret.timer_flags & kTreasure) {
        const u8 counter = secret.timer_flags - 1;
        secret.timer_flags = counter;
        if (counter & kTreasure) return true;
        u16 bonus;
        do {
            bonus = next_wind_random(g) & 7;
        } while (bonus == 0);
        Burst treasure = burst_at_cell(secret, kTreasureFrameBase + bonus);
        treasure.y -= kTreasureDropHeight;
        spawn_effect_burst(g, treasure, 0, 0, 1);
        open_secret(g, secret);
        return true;
    }

    // Other secrets count at most one hit every six frames (one timestamp for all of them).
    const u16 now = s.per_life.clock.sprite_pass_counter;
    const i16 since = now - s.session.last_effect_tick;
    if (std::abs(since) < static_cast<int>(kHitRateLimit)) return false;
    s.session.last_effect_tick = now;

    // Every hit from here on throws something from the secret's cell (SetEffectOriginFromRecord).
    const u8 counter = secret.timer_flags;
    if (!(counter & kBreakable)) return throw_at_attacker(g, secret, weapon_slot, random_pickup_frame(g), 1);
    if (counter == kWallLastHit) {
        secret.timer_flags = 0;
        spawn_effect_burst(g, burst_at_cell(secret, rubble_frame(g)), 32, -48, 2);
        // quirk: the castle gorilla's level keeps the rubble burst's count of 2 (triggers.md 4).
        if (s.game.current_level == kLevelCastleGorilla) return throw_at_attacker(g, secret, weapon_slot, kRedStarFrame, 2);
        return throw_at_attacker(g, secret, weapon_slot, kExtraSignFrame, 4);
    }
    spawn_effect_burst(g, burst_at_cell(secret, rubble_frame(g)), 48, -96, 4);
    return count_hit(g, secret);
}

// Opens every secret cell connected to `first` (8-neighbourhood, distances modulo 256), in the
// original's order: each pass scans the table from the top around the current centre; every cell
// it opens is pushed and later becomes a centre itself (the original's stack).
void open_connected_secrets(Sim& g, u16 first) {
    GameState& s = g.st;
    auto& secrets = s.live.cell_changes;
    std::array<u8, assets::kCellChangeCount> marks{};   // CellChangeMarks: opened in this flood
    std::array<u16, assets::kCellChangeCount + 1> pending{};
    std::size_t depth = 0;
    u16 centre = first;
    for (;;) {
        for (std::size_t j = 0; j < assets::kCellChangeCount; ++j) {
            const u16 cell = secrets[j].cell;
            if (cell == assets::kCellConsumed || cell == centre) continue;
            if (wrapped_distance(cell_column(cell), cell_column(centre)) > 1) continue;
            if (wrapped_distance(cell_row(cell), cell_row(centre)) > 1) continue;
            if (marks[j] != 0) continue;
            ++marks[j];
            pending[depth++] = cell;
            open_secret(g, secrets[j]);   // ApplyCellChangeRecord
        }
        if (depth == 0) return;
        centre = pending[--depth];
    }
}

}  // namespace

namespace effects_detail {

// TriggerCellChangeGroup: a secret cell is in reach when its column is within one of the
// weapon's (modulo 256) and its top within 16 pixels of 16 pixels above the weapon's feet. Every
// secret in reach, in table order, consumes the weapon and takes the hit; the first that is due
// opens with its connected secrets and ends the scan.
bool hit_secret_cells(Sim& g, unsigned weapon_slot) {
    GameState& s = g.st;
    const SlotHeader& weapon = s.slots.header(weapon_slot);
    const int weapon_col = tile_of(weapon.x);
    const int weapon_top = weapon.y - 16;
    auto& secrets = s.live.cell_changes;
    for (std::size_t k = 0; k < assets::kCellChangeCount; ++k) {
        const u16 cell = secrets[k].cell;
        if (cell == assets::kCellConsumed) continue;
        if (wrapped_distance(cell_column(cell), weapon_col) > 1) continue;
        // In 16 bits the original gets the same answer: the difference never reaches 2^16 - 16.
        if (std::abs(cell_row(cell) * 16 - weapon_top) >= static_cast<int>(kHitReach)) continue;
        free_render_slot(g, weapon_slot);
        if (!strike_secret(g, secrets[k], weapon_slot)) continue;
        open_connected_secrets(g, cell);
        return true;
    }
    return false;
}

}  // namespace effects_detail
}  // namespace pre2
