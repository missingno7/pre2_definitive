#include <cstdio>
#include <memory>

#include "game/level.hpp"
#include "game/sim.hpp"

namespace {

bool run(pre2::u8 width, bool keep_vacated_tiles) {
    using namespace pre2;
    constexpr u16 block_cell = 0x1000 + 40;   // synthetic block outside the view
    constexpr u16 trigger_cell = 0x1000 + 50;
    constexpr u8 original_tile = 177;
    auto state = std::make_unique<GameState>();
    auto output = std::make_unique<StepOutput>();
    const GameConfig config{.trap_fill_bugfix = keep_vacated_tiles};
    const SimAssets assets;
    Sim sim{*state, assets, config, *output};
    state->level.loaded_level = kLevelCastleGorilla;
    for (auto& trigger : state->live.proximity_triggers) trigger.state = assets::kProximityIdle;
    auto& block = state->live.proximity_triggers[0];
    block = {block_cell, width, 1, trigger_cell, 0xFFFF, 2};
    state->slots.player.x = 50 * 16;
    state->slots.player.y = 16 * 16;
    for (unsigned col = 0; col < width; ++col) state->level.map[block_cell + col] = original_tile;

    update_proximity_triggers(sim);
    if (block.map_offset != block_cell || block.state != assets::kProximityFired) return false;
    auto& pass = state->per_life.clock.sprite_pass_counter;
    for (pass = 1; pass < 9; ++pass) {
        update_proximity_triggers(sim);
        const unsigned rises = pass / 4;
        if (block.map_offset != block_cell - 256 * rises || block.steps != 2 - rises) return false;
        for (unsigned col = 0; col < width; ++col) {
            if (state->level.map[block.map_offset + col] != original_tile) return false;
            for (unsigned row = 0; row < rises; ++row) {
                const u8 expected = keep_vacated_tiles ? original_tile : tables::kTrapFillLevel8Width4[row][col];
                if (state->level.map[block_cell - 256 * row + col] != expected) return false;
            }
        }
    }
    return block.state == assets::kProximityIdle && block.bank_cursor == 0xFFFF - 2 * width;
}

}  // namespace

int main() {
    for (pre2::u8 width : {2, 4}) {
        for (bool keep : {false, true}) {
            if (run(width, keep)) continue;
            std::printf("Rising block failed with width %u and intended-fill mode %d.\n", unsigned(width), keep);
            return 1;
        }
    }
}
