// A kill that gives more popups than the pool has left shortens the last one again and again
// (entities.md 9). Its life, a word, goes below 0 and then lasts about 65,500 frames.
#include <cstdio>
#include <memory>

#include "game/effects.hpp"
#include "game/effects_internal.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"

int main() {
    using namespace pre2;
    auto state = std::make_unique<GameState>();
    auto output = std::make_unique<StepOutput>();
    const GameConfig config;
    const SimAssets assets;
    Sim sim{*state, assets, config, *output};
    reset_render_slots(*state);
    auto& popups = state->slots.popups;
    constexpr unsigned kTaken = 13;
    for (unsigned n = 0; n < kTaken; ++n) spawn_score_popup(sim, 0x4A, kSlotPlayer);

    auto& creature = state->slots.creatures[0];
    creature.x = 100;
    creature.y = 50;
    set_slot_frame(sim, kSlotCreature0, 0x140);
    creature.owner = SpawnerRef{0};
    creature.hit_counter = 44;   // eleven bounces: eight popups
    state->live.spawners.count = 1;
    effects_detail::kill_creature(sim, 0, kSlotPlayer);

    // The three that find a place live 44 frames, less 4 for each popup still to come. The five
    // others shorten the third.
    const u16 expected[] = {44 - 4 * 8, 44 - 4 * 7, static_cast<u16>(44 - 4 * 6 - 4 * (5 + 4 + 3 + 2 + 1))};
    for (unsigned n = 0; n < 3; ++n) {
        const PopupSlot& popup = popups[kTaken + n];
        if (popup.life == expected[n] && popup.x == 100 + 9 * int(n) && popup.y == 50 + 7 * int(n)) continue;
        std::printf("FAIL: popup %u lives %d frames at %d,%d\n", n, popup.life, popup.x, popup.y);
        return 1;
    }
    for (int frame = 0; frame < 44; ++frame) tick_score_popups(sim);
    if (!popups[kTaken].is_free() || !popups[0].is_free() || popups[15].is_free() || creature.x != 100) {
        std::puts("FAIL: every popup but the shortened one ends after its frames");
        return 1;
    }
}
