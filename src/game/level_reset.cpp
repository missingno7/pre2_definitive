// Level resets: ResetLevelState (MODULE3 cs:5237), RestoreSceneryMap (cs:52D2), ResetRenderSlots
// (cs:55FC) of c/level.c. game-state.md 2 and 4.2, triggers.md 3.
// ResetItemTally / ResetItemTallyEs (cs:51DF) are the pure data helper reset_item_tally of
// game/state.hpp (clear_counts = false for the ES = A000h exit path); the runtime calls it.
#include <cstddef>

#include "game/level.hpp"
#include "game/level_internal.hpp"
#include "game/pools.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/tables/level.hpp"

namespace pre2 {

// ResetRenderSlots (MODULE3 cs:55FC): words 4F1Ch..5732h = 0, then every slot's frame FFFFh and
// blink 0, PlayerX/Y = LevelStartX/Y (state.hpp reset_render_slots); identity rule (d).
// c/level.c ResetRenderSlots: pre2_pools_reset (the widescreen simulation's pools back to their
// initial capacities; classic: nothing).
void reset_render_slots(Sim& g) {
    reset_render_slots(g.st);
    pools_reset(g.st);
    bump_all_slot_generations(g);
}

// RestoreSceneryMap (MODULE3 cs:52D2): each pristine bank record back into the map, `cols` bytes
// per row (CL = width, CH = 0 from ResetLevelState's rep stosw), rows 100h apart; offsets wrap
// inside the 64K segment.
void restore_scenery_map(Sim& g) {
    LevelState& lv = g.st.level;
    for (u8 i = 0; i < lv.pristine_block_count; ++i) {
        const PristineBlock& blk = lv.pristine_bank[i];
        u16 di = blk.map_offset;
        const u16 count = blk.cols;
        u8 rows = blk.rows;
        unsigned n = 0;
        do {
            u16 d = di;
            for (u16 k = 0; k < count; ++k) {
                const u8 v = blk.cells[n++];
                if (lv.map[d] != v) {
                    lv.map[d] = v;
                    note_map_cell_changed(g, d);
                }
                d = w16(d + 1);
            }
            di = w16(di + 0x100);
            rows = b8(rows - 1);
        } while (rows != 0);
    }
}

// ResetLevelState (MODULE3 cs:5237), game-state.md 2 in order. ShakeRows (6BF8h) is cleared with
// the per-life block.
void reset_level_state(Sim& g) {
    GameState& s = g.st;
    reset_life_block(s);        // 6BC4h..6C0Bh = 0
    restore_level_block(s);     // 9203h -> 815Eh, 10A5h bytes
    s.slots.player.sub_anim_key = 0;
    s.present.prev_camera_col = 0x55AA;
    s.life.popup_ring_head = 0;   // 4F76h: trail slot 0
    reset_render_slots(g);
    set_level_palette(g);
    for (std::size_t k = 0; k < kFlakeCount; ++k) {
        (void)next_wind_random(g);   // quirk: the first draw of each pair is discarded
        const u8 r2 = next_wind_random(g);
        s.life.flake_table[k] = static_cast<u16>(r2 * 0x101u);
    }
    reset_fireflies(s);         // 50h words 55AAh
    restore_scenery_map(g);
    free_chain_dots(s);         // DebrisRecord 78h bytes FFh
    free_l5_projectiles(s);     // L5Projectile 37h bytes FFh
    s.life.energy = 3;
    s.level9.level9_script_ptr = kLevel9NotStarted;
    s.life.script_pointer = tables::kLevelWindScript[s.game.current_level];
    s.life.script_frame_counter = 0;
}

}  // namespace pre2
