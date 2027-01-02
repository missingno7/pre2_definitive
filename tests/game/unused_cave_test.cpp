// A hero who crouches in the air over the map's last column stands in the cell FFFFh of the unused
// cave records. They lead nowhere (docs/DEVIATIONS.md "Unused caves").
#include <cstdio>
#include <memory>

#include "game/level.hpp"
#include "game/sim.hpp"

int main() {
    using namespace pre2;
    auto state = std::make_unique<GameState>();
    auto output = std::make_unique<StepOutput>();
    const GameConfig config;
    const SimAssets assets;
    Sim sim{*state, assets, config, *output};
    for (auto& cave : state->live.cave_triggers) cave = {0xFFFF, 0xFFFF, 0xFFFF, 0xFF};
    state->per_life.player.landing_block_timer = 4;
    state->slots.player.x = 4080;
    state->slots.player.y = -1;
    const bool unused = try_cave_trigger_begin(sim).found;
    state->live.cave_triggers[3] = {cell_at(i16{320}, i16{160}), 0, 0, 0};
    state->slots.player.x = 320;
    state->slots.player.y = 160;
    const CaveTriggerHit used = try_cave_trigger_begin(sim);
    if (unused || !used.found || used.index != 3) {
        std::puts("Only a cave that exists is taken.");
        return 1;
    }
}
