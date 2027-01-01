#include <cstdio>
#include <limits>
#include <memory>

#include "game/effects.hpp"
#include "game/original_layout.hpp"
#include "game/sim.hpp"

int main() {
    using namespace pre2;
    auto state = std::make_unique<GameState>();
    auto output = std::make_unique<StepOutput>();
    const GameConfig config;
    const SimAssets assets;
    Sim sim{*state, assets, config, *output};
    auto& lower = state->slots.projectiles[0];
    auto& hero = state->slots.player;
    constexpr i16 first_y = std::numeric_limits<i16>::min();
    constexpr i16 last_y = std::numeric_limits<i16>::max();
    constexpr u8 height = std::numeric_limits<u8>::max();
    // The unset-animation frame reads metrics from the template. Use synthetic values to
    // exercise the full byte range of a sprite's height.
    state->level.block_template.cell_changes[51].saved_tile = 16;
    state->level.block_template.cell_changes[51].timer_flags = height;
    lower.frame = hero.frame = frame_number(kNullRecordImageX);
    hero.vel_y = 160;
    const auto test = [&] { return test_hitbox_overlap(sim, kSlotProjectile0, kSlotPlayer); };

    lower.y = hero.y = first_y + height;
    const auto deepest = test();
    if (!deepest.touching || !deepest.landing || deepest.landing_depth != height) {
        std::puts("A landing can use the full byte height.");
        return 1;
    }

    --lower.y;
    --hero.y;
    const auto wrapped_top = test();
    if (wrapped_top.touching || wrapped_top.landing) {
        std::puts("A wrapped top edge fails the signed vertical comparison.");
        return 1;
    }

    lower.y = first_y;
    hero.y = last_y;
    const auto wrapped_distance = test();
    if (wrapped_distance.touching || wrapped_distance.landing) {
        std::puts("A short wrapped distance alone does not make the boxes overlap.");
        return 1;
    }
}
