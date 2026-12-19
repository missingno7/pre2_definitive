// Caves and rising blocks: GetPlayerTile, TryCaveTrigger and UpdateProximityTriggers of
// c/level.c. triggers.md 1..3, proximity-trap-residue.md 7, bosses.md 3.
//
// A cave is a hidden passage: crouching on its entry cell moves the player to its destination
// and pans the camera there. A rising block (the reconstruction's proximity trigger) is a block
// of map cells that slides up one row at a time once the player comes near its trigger cell.
#include <array>

#include "core/trap.hpp"
#include "game/effects.hpp"
#include "game/level.hpp"
#include "game/level_internal.hpp"
#include "game/objects.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/tables/level.hpp"
#include "game/wind.hpp"

namespace pre2 {

using namespace level_detail;

// GetPlayerTile.
u16 player_cell(const Sim& g) { return cell_at(g.st.slots.player.x, g.st.slots.player.y); }

// ---- caves (TryCaveTrigger) --------------------------------------------------------------------

namespace {

inline constexpr u16 kCavePanRightLimitCol = 0xEC;   // the right scroll limit while the camera pans
inline constexpr u8 kCavePanRowStep = 16;             // the pan moves whole rows

// Pans the camera to (target_col, target_row), rows first, one row or column at a time; the edges
// are loaded at every step. The pan compares the low bytes of CameraRow / CameraCol and ignores the
// scroll's limit report: a target the scroll cannot reach makes the original loop forever.
void pan_camera(Sim& g, u8 target_col, u8 target_row, bool widescreen) {
    GameState& s = g.st;
    while ((s.camera.camera_row & 0xFF) != target_row) {
        const bool down = (s.camera.camera_row & 0xFF) < target_row;
        const bool scrolled = down ? scroll_view_down(g, kCavePanRowStep) : scroll_view_up(g, kCavePanRowStep);
        if (!scrolled) {
            unreachable_quirk(widescreen ? "TryCaveTrigger: widescreen camera row target out of scroll range"
                                         : "TryCaveTrigger: camera row target out of scroll range (endless pan)");
        }
    }
    while ((s.camera.camera_col & 0xFF) != target_col) {
        const bool right = (s.camera.camera_col & 0xFF) < target_col;
        const bool scrolled = right ? scroll_view_right(g) : scroll_view_left(g);
        if (!scrolled) {
            unreachable_quirk(widescreen ? "TryCaveTrigger: widescreen camera column target out of the region's interval"
                                         : "TryCaveTrigger: camera column target out of scroll range (endless pan)");
        }
    }
}

// The level-5 tree: entering its cave resets the fight (bosses.md 3).
void enter_level5_tree_cave(Sim& g) {
    GameState& s = g.st;
    s.live.header.level_flags.end_descent();
    s.level5.tree_hit_recoil = 0;
    s.level5.tree_hits_left = 5;
    s.level5.tree_phase &= 0xFF00;   // only the low byte is written
    s.level5.tree_foliage_frame = 0;
    s.level5.tree_branch_a_pose = 1;
    s.level5.tree_branch_b_pose = 0;
    s.level5.tree_step_timer = 110;
    s.level5.tree_steps_left = 8;
    // The original fills 69h bytes with FFh from slot 91 on: slots 91..96 lose their frames
    // (identity rule (b)).
    for (unsigned i = 0; i < 6; ++i) {
        if (!s.slots.terrain[i].is_free()) bump_slot_generation(g, kSlotTerrain0 + i);
    }
    level5_fill_terrain_slots(s);
}

}  // namespace

// Head, up to the ClearStaggeredBlocks call: a crouch landing (LandingBlockTimer) on a cave's entry
// cell, without the glider.
CaveTriggerHit try_cave_trigger_begin(Sim& g) {
    GameState& s = g.st;
    if (s.per_life.player.landing_block_timer == 0) return {};
    if (s.per_life.player.has_glider) return {};
    const u16 cell = player_cell(g);
    for (u8 k = 0; k < assets::kCaveTriggerCount; ++k) {
        // quirk: an unused record (0xFFFF) matches the player cell (FFh, FFh) (triggers.md 2).
        if (s.live.cave_triggers[k].source_tile == cell) {
            note_camera_cut(g, CameraCut::Room);
            s.slots.player.vel_x = 0;
            s.slots.player.vel_y = 0;
            return CaveTriggerHit{true, k};
        }
    }
    return {};
}

// Body after ClearStaggeredBlocks, up to the RevealLevelColumns call.
void try_cave_trigger_finish(Sim& g, u8 index) {
    GameState& s = g.st;
    s.per_life.follow.fine_scroll = 0;
    s.view.modern.fine_x = 0;   // the modern camera: the pan below is in whole columns
    const assets::CaveTrigger cave = s.live.cave_triggers[index];
    const u16 saved_limit = s.live.header.camera_right_limit_col;
    s.live.header.camera_right_limit_col = kCavePanRightLimitCol;
    s.slots.player.x = (cave.dest & 0xFF) * 16;   // the destination cell's top-left corner
    s.slots.player.y = (cave.dest >> 8) * 16;
    u8 target_col = cave.camera & 0xFF;
    u8 target_row = cave.camera >> 8;
    if (s.view.has_region()) {
        // c/level.c TryCaveTrigger (variant): the arrival region is selected first and its camera
        // column clamped into that region (pre2_view_cave); the row target is clamped to the
        // view's last row. The pan crosses regions, so the camera interval temporarily includes
        // the departure column; the original's Y-then-X pan with its edge loads runs at every
        // step; then a full redraw is requested.
        ViewState& v = s.view;
        target_col = view_cave(g, cave.gate, target_col) & 0xFF;
        const unsigned max_row = s.level.map_rows > v.geo.rows ? s.level.map_rows - v.geo.rows : 0;
        if (target_row > max_row) target_row = static_cast<u8>(max_row);
        const u16 min_col = v.camera_min_col;
        const u16 max_col = v.camera_max_col;
        if (v.camera_min_col > s.camera.camera_col) v.camera_min_col = s.camera.camera_col;
        if (v.camera_max_col < s.camera.camera_col) v.camera_max_col = s.camera.camera_col;
        pan_camera(g, target_col, target_row, true);
        v.camera_min_col = min_col;
        v.camera_max_col = max_col;
        s.present.request_full_redraw();
        s.present.overlay_tiles_in_view = 1;
    }
    pan_camera(g, target_col, target_row, false);   // the variant has arrived: nothing to do
    s.live.header.camera_right_limit_col = saved_limit;
    s.per_life.follow.scroll_follow_gate = cave.gate;
    s.per_life.player.landing_block_timer = 0;
    if (s.game.current_level == kLevelTower) enter_level5_tree_cave(g);
    // The modern camera (project's own rule): a free arrival is placed by its controller before
    // the reveal; a locked room keeps the record's camera.
    if (cave.gate == 0) seed_modern_camera(g);
    // One frame of the arrival, drawn before the reveal.
    redraw_overlay_tiles(g);
    copy_ring_window_to_page(g);
    update_platforms(g);
    show_pickups_in_view(g);
    update_objects(g);
    draw_sprite_objects(g);
}

// The rest of the cave frame after its DrawSpriteObjects (split for the observer's nested-frame
// point, which the reference takes right after the sprite pass: level.c TryCaveTrigger).
void try_cave_trigger_finish_tail(Sim& g) {
    draw_foreground_over_sprites(g);
    update_flies(g);
    step_wind(g);
    update_snow(g);
}

// ---- rising blocks (UpdateProximityTriggers) ---------------------------------------------------

namespace {

inline constexpr u8 kRisingBlockShake = 7;   // ShakeMagnitude while a block rises
inline constexpr u16 kTriggerReach = 8;      // cells right of the trigger cell that set it off

// Byte j of the row a rising block leaves behind, read at pristine-bank offset cursor + j
// (proximity-trap-residue.md 7.2, 7.3: decision D1, explicit fill tables). The cursor is always
// 0xFFFF - (k - 1) * cols at step k (ResetLevelState restores the template's 0xFFFF after
// SavePristineTriggerRows wrote the real one), so the step number is recovered from it.
u8 trap_fill_byte(const Sim& g, u16 cursor, u8 cols, unsigned j) {
    const unsigned back = 0xFFFFu - cursor;
    if (cols == 0 || back % cols != 0) {
        unreachable_quirk("UpdateProximityTriggers: bank cursor not 0xFFFF-derived (fill outside the D1 tables)");
    }
    const unsigned step = back / cols + 1;   // k = 1..
    switch (g.st.level.loaded_level) {
    case 8:
        if (cols == 2) return tables::kTrapFillLevel8Width2[step == 1 ? 0 : 1][j];
        if (cols == 4) return tables::kTrapFillLevel8Width4[step == 1 ? 0 : 1][j];
        break;
    case 0x0D:
        if (cols == 4 && step <= tables::kTrapFillLevel13Width4.size()) return tables::kTrapFillLevel13Width4[step - 1][j];
        break;
    default:
        break;
    }
    unreachable_quirk("UpdateProximityTriggers: trap shape outside the shipped fill tables");
}

// Writes `tile` into the map at `cell` and redraws the cell if it is visible.
void put_tile(Sim& g, u16 cell, u8 tile) {
    std::array<u8, kMapBytes>& map = g.st.level.map;
    if (map[cell] != tile) {
        map[cell] = tile;
        note_map_cell_changed(g, cell);
    }
    redraw_tile_if_visible(g, tile, cell);
}

// A fired block rises one row every fourth frame: each cell from the row above the block down to
// its second-lowest row takes the cell below it (top to bottom, left to right); the lowest row,
// left behind, is filled from the pristine bank (or, with cfg.trap_fill_bugfix, keeps its tiles).
void raise_block(Sim& g, assets::ProximityTrigger& block) {
    GameState& s = g.st;
    s.per_life.shake.magnitude = kRisingBlockShake;
    if ((s.per_life.clock.sprite_pass_counter & 3) != 0) return;
    const u8 cols = block.cols;
    u16 cell = block.map_offset - 256;   // the row above the block
    for (unsigned row = 0; row < byte_count(block.rows); ++row) {
        for (unsigned col = 0; col < byte_count(cols); ++col) {
            put_tile(g, cell, s.level.map[cell_below(cell)]);
            ++cell;
        }
        cell += 256 - cols;
    }
    block.map_offset -= 256;
    // `cell` is now the first cell of the row left behind.
    if (!g.cfg.trap_fill_bugfix) {
        for (unsigned j = 0; j < byte_count(cols); ++j) {
            put_tile(g, cell, trap_fill_byte(g, block.bank_cursor, cols, j));
            ++cell;
        }
    }
    block.bank_cursor -= static_cast<i8>(cols);   // the width read as a signed byte (no block is 128 wide)
    --block.steps;
    if (block.steps == 0) block.state = assets::kProximityIdle;
}

}  // namespace

// UpdateProximityTriggers: a waiting block holds its trigger cell in `state`; it fires when the
// player's cell is the trigger cell or up to eight cells after it (the cell difference: the same
// row, or across the row end near column 255).
void update_proximity_triggers(Sim& g) {
    GameState& s = g.st;
    const u16 player = player_cell(g);
    for (assets::ProximityTrigger& block : s.live.proximity_triggers) {
        if (block.state == assets::kProximityIdle) continue;
        if (block.state == assets::kProximityFired) {
            raise_block(g, block);
            continue;
        }
        const u16 cells_after = player - block.state;
        if (cells_after <= kTriggerReach) {
            block.state = assets::kProximityFired;
            s.per_life.shake.magnitude = kRisingBlockShake;
        }
    }
}

}  // namespace pre2
