// Level resets: ResetLevelState, RestoreSceneryMap and ResetRenderSlots of c/level.c.
// game-state.md 2 and 4.2, triggers.md 3.
// ResetItemTally / ResetItemTallyEs are the pure data helper reset_item_tally of game/state.hpp
// (clear_counts = false for the exit path that keeps the counts); the runtime calls it.
#include <cstddef>

#include "game/level.hpp"
#include "game/level_internal.hpp"
#include "game/pools.hpp"
#include "game/present.hpp"
#include "game/random.hpp"
#include "game/sim.hpp"
#include "game/tables/level.hpp"

namespace pre2 {

using namespace level_detail;

// ResetRenderSlots: every render slot empty, the player at the level start (state.hpp
// reset_render_slots); identity rule (d). c/level.c ResetRenderSlots: pre2_pools_reset (the
// widescreen simulation's pools back to their initial capacities; classic: nothing).
void reset_render_slots(Sim& g) {
    reset_render_slots(g.st);
    pools_reset(g.st);
    bump_all_slot_generations(g);
}

// RestoreSceneryMap: each rising block's area as the level was loaded (the pristine bank, saved by
// LoadLevel) back into the map, `cols` cells per row. The width is a full byte here: in the
// original the count's high byte is the 0 ResetLevelState leaves. Cells wrap at the map's end.
void restore_rising_blocks(Sim& g) {
    LevelState& lv = g.st.level;
    for (u8 i = 0; i < lv.pristine_block_count; ++i) {
        const PristineBlock& saved = lv.pristine_bank[i];
        u16 row_start = saved.map_offset;
        unsigned n = 0;
        for (unsigned row = 0; row < byte_count(saved.rows); ++row) {
            u16 cell = row_start;
            for (unsigned col = 0; col < saved.cols; ++col) {
                const u8 tile = saved.cells[n++];
                if (lv.map[cell] != tile) {
                    lv.map[cell] = tile;
                    note_map_cell_changed(g, cell);
                }
                ++cell;
            }
            row_start = cell_below(row_start);
        }
    }
}

// ResetLevelState, game-state.md 2 in order. ShakeRows is cleared with the per-life block.
void reset_level_state(Sim& g) {
    GameState& s = g.st;
    reset_life_block(s);
    g.report(LifeReset{});
    restore_level_block(s);     // the level's state block from its template
    s.slots.player.sub_anim_key = kNoIdleVariation;
    s.tile_view.request_full_redraw();
    s.life.dust_head = 0;                 // the dust starts at its first slot
    reset_render_slots(g);
    set_level_palette(g);
    for (std::size_t k = 0; k < kFlakeCount; ++k) {
        (void)next_wind_random(g);   // quirk: the first draw of each pair is discarded
        const u8 r = next_wind_random(g);
        s.life.flake_table[k] = r * 0x101u;   // the draw in both bytes
    }
    reset_flies(s);
    restore_rising_blocks(g);
    free_chain_dots(s);
    free_tree_leaves(s);
    s.per_life.health.hearts = PlayerHealth::kFullHearts;   // the block's clear zeroed both counts
    s.level9.level9_script = kLevel9NotStarted;
    s.life.wind = WindLife{tables::kLevelWindScript[s.game.current_level], 0};
}

}  // namespace pre2
