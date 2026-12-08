// Effects: secret cells, the cell-change records (recon c/effects.c TriggerCellChangeGroup,
// TickCellChangeTimer, ApplyCellChangeRecord and its shared tails, SetEffectOriginFromRecord).
// triggers.md 4.
#include "game/effects.hpp"

#include <array>
#include <cstddef>

#include "core/trap.hpp"
#include "game/effects_internal.hpp"
#include "game/player.hpp"
#include "game/present.hpp"

namespace pre2 {

using namespace effects_detail;

namespace {

using assets::CellChange;

// SetEffectOriginFromRecord (cs:8BF6): EffectOriginX = column * 16, EffectOriginY = row * 16.
void set_effect_origin_from_record(Sim& g, const CellChange& r) {
    g.st.scratch.effect_origin_x = static_cast<u16>((r.cell & 0xFF) << 4);
    g.st.scratch.effect_origin_y = static_cast<u16>(((r.cell >> 8) & 0xFF) << 4);
}

// cell_change_apply (loc_8B77): SecretCellsRevealed + 1, the record consumed, the saved tile
// into the map at row * 256 + column; a cell inside the 20 x 12 window is repainted at once.
void cell_change_apply(Sim& g, CellChange& r) {
    GameState& s = g.st;
    s.level.secret_cells_revealed = static_cast<u16>(s.level.secret_cells_revealed + 1);
    const u16 cell = r.cell;
    r.cell = assets::kCellConsumed;
    const u8 tile = r.saved_tile;
    s.level.map[cell] = tile;
    const u8 col = lo8(cell);
    const u8 row = hi8(cell);
    const u8 cam_col = lo8(s.camera.camera_col);
    const u8 cam_row = lo8(s.camera.camera_row);
    // c/effects.c cell_change_apply (variant): the view's columns and summary rows.
    if (col < cam_col) return;
    if (static_cast<u8>(col - cam_col) >= s.view.geo.cols) return;
    if (row < cam_row) return;
    if (static_cast<u8>(row - cam_row) >= s.view.geo.summary_rows) return;
    // The ring models the original 20x12 window: the widescreen simulation paints only its cells
    // (presentation bookkeeping; the wide view is drawn from the map).
    if (static_cast<u8>(col - cam_col) < 20 && static_cast<u8>(row - cam_row) < 12) blit_tile_to_ring(g, tile, cell);
    s.camera.anim_visible_flag = 1;
    s.camera.grid_dirty_flag = 1;
    s.present.prev_camera_col = 0x55AA;   // PrevCameraCol: full redraw request
}

// ApplyCellChangeRecord (cs:8B6E): CF = 1 always.
bool apply_cell_change_record(Sim& g, CellChange& r) {
    cell_change_apply(g, r);
    return true;
}

// cell_change_frame: the rock-burst frame, 132h on level 3, 12Ch on levels 6 and 7, else 134h.
u16 cell_change_frame(const Sim& g) {
    const u8 lv = g.st.game.current_level;
    if (lv == 3) return 0x132;
    if (lv == 6 || lv == 7) return 0x12C;
    return 0x134;
}

// cell_change_countdown (loc_8B61): +2 - 1; when it borrowed, the record is applied (CF = 1).
bool cell_change_countdown(Sim& g, CellChange& r) {
    const u8 b = r.timer_flags;
    r.timer_flags = static_cast<u8>(b - 1);
    if (b < 1) {
        cell_change_apply(g, r);
        return true;
    }
    return false;
}

// cell_change_tail_b43 (loc_8B43): EffectFrame = `frame`, a burst of `count` toward the attacker
// (30h when its reference value is negative, else -30h; Y seed FF90h), then the countdown. The
// reference is PlayerFacing for slot 0, the projectile's +6 velocity for slots 2..5 (si >= 4F1Ch).
bool cell_change_tail_b43(Sim& g, CellChange& r, unsigned slot, u16 frame, u16 count) {
    GameState& s = g.st;
    s.scratch.effect_frame = frame;
    bool negative;
    if (slot >= kSlotPlayer) {
        if (slot < kSlotProjectile0 || slot >= kSlotTrail0)
            unreachable_quirk("effects: cell-change hit from a slot that is not a follower");
        negative = s16(s.slots.projectiles[slot - kSlotProjectile0].vel_x) < 0;
    } else {
        negative = s16(s.slots.player.facing) < 0;
    }
    const u16 ax = negative ? static_cast<u16>(0x30) : neg16(0x30);
    spawn_effect_burst(g, ax, 0xFF90, count);
    return cell_change_countdown(g, r);
}

// TickCellChangeTimer (cs:8A5A): the hit spark, then by +2: armed records (80h) count down and
// report due (the bonus item and the reveal when the count leaves 80h..FFh); the other modes are
// rate-limited by LastEffectTick (6 SpritePassCounter steps) and burst particles.
bool tick_cell_change_timer(Sim& g, CellChange& r, unsigned slot) {
    GameState& s = g.st;
    const u16 cell = r.cell;
    emit_player_trail_at(g, static_cast<u16>(((cell & 0xFF) << 4) + 8), static_cast<u16>(((cell >> 8) << 4) + 0x0C));

    if (r.timer_flags & 0x80) {
        const u8 b = static_cast<u8>(r.timer_flags - 1);
        r.timer_flags = b;
        if (b & 0x80) return true;   // loc_8BE8: due, not applied
        set_effect_origin_from_record(g, r);
        u16 rnd;
        do {
            rnd = static_cast<u16>(next_wind_random(g) & 7);
        } while (rnd == 0);
        s.scratch.effect_frame = static_cast<u16>(rnd + 0x6E);
        s.scratch.effect_origin_y = static_cast<u16>(s.scratch.effect_origin_y - 0x70);
        spawn_effect_burst(g, 0, 0, 1);
        cell_change_apply(g, r);
        return true;
    }

    const u16 ticks = s.per_life.sprite_pass_counter;
    const u16 diff = abs16(static_cast<u16>(ticks - s.session.last_effect_tick));
    if (diff < 6) return false;
    s.session.last_effect_tick = ticks;
    set_effect_origin_from_record(g, r);

    const u8 f = r.timer_flags;
    if (!(f & 0x40)) {   // loc_8B40: a random item particle
        const u16 frame = random_debris_frame(g);
        return cell_change_tail_b43(g, r, slot, frame, 1);
    }
    if (f == 0x40) {     // loc_8AF7: the last hit of a breakable cell
        r.timer_flags = 0;
        s.scratch.effect_frame = cell_change_frame(g);
        spawn_effect_burst(g, 0x20, 0xFFD0, 2);
        u16 ax = 0x136;
        u16 cx = 2;   // quirk: level 8 keeps CX = 2 from the rock burst (triggers.md 4)
        if (s.game.current_level != 8) {
            ax = 0xE5;
            cx = 4;
        }
        return cell_change_tail_b43(g, r, slot, ax, cx);
    }
    // loc_8B19: a breakable cell, not the last hit
    s.scratch.effect_frame = cell_change_frame(g);
    spawn_effect_burst(g, 0x30, 0xFFA0, 4);
    return cell_change_countdown(g, r);
}

}  // namespace

namespace effects_detail {

// TriggerCellChangeGroup (cs:899E): a record within one column (8-bit difference) and 16 pixels
// vertically of the follower kills the follower and ticks; the first due record clears
// CellChangeMarks and flood-fills its 8-neighbourhood (each applied record a further centre).
bool trigger_cell_change_group(Sim& g, unsigned slot) {
    GameState& s = g.st;
    const SlotHeader& f = s.slots.header(slot);
    const u8 al = lo8(sar16(f.x, 4));
    const u16 bp = static_cast<u16>(f.y - 0x10);
    auto& recs = s.live.cell_changes;
    for (std::size_t k = 0; k < assets::kCellChangeCount; ++k) {
        const u16 dx = recs[k].cell;
        if (dx == assets::kCellConsumed) continue;
        u8 bl = static_cast<u8>(lo8(dx) - al);
        if (bl & 0x80) bl = neg8(bl);
        if (bl > 1) continue;
        u16 bx = static_cast<u16>((dx >> 8) << 4);
        bx = static_cast<u16>(bx - bp);
        if (s16(bx) < 0) bx = neg16(bx);
        if (bx >= 0x10) continue;
        free_render_slot(g, slot);
        if (!tick_cell_change_timer(g, recs[k], slot)) continue;

        // The cluster: marks cleared, worklist of the pushed cells (the ASM's stack).
        s.scratch.cell_change_marks.fill(0);
        std::array<u16, assets::kCellChangeCount + 1> stack{};
        std::size_t depth = 0;
        u16 pivot = dx;
        for (;;) {
            for (std::size_t j = 0; j < assets::kCellChangeCount; ++j) {
                const u16 cell = recs[j].cell;
                if (cell == assets::kCellConsumed || cell == pivot) continue;
                u8 c = static_cast<u8>(lo8(cell) - lo8(pivot));
                if (c & 0x80) c = neg8(c);
                if (c > 1) continue;
                u8 r = static_cast<u8>(hi8(cell) - hi8(pivot));
                if (r & 0x80) r = neg8(r);
                if (r > 1) continue;
                if (s.scratch.cell_change_marks[j] != 0) continue;
                s.scratch.cell_change_marks[j] = static_cast<u8>(s.scratch.cell_change_marks[j] + 1);
                stack[depth++] = cell;
                apply_cell_change_record(g, recs[j]);
            }
            if (depth == 0) break;
            pivot = stack[--depth];
        }
        return true;
    }
    return false;
}

}  // namespace effects_detail
}  // namespace pre2
