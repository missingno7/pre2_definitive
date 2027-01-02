// A hit in the tree's last phase at pose 0: the branch is gone, no weapon and no touch reaches it,
// until the next step brings it back to pose 0 (bosses.md 3.3).
#include <cstdio>
#include <memory>

#include "game/boss.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/tables/boss.hpp"

int main() {
    using namespace pre2;
    auto state = std::make_unique<GameState>();
    auto output = std::make_unique<StepOutput>();
    GameConfig config;
    config.margin_sources = GameConfig::MarginSources::None;
    const SimAssets assets;
    Sim sim{*state, assets, config, *output};
    reset_render_slots(*state);
    const auto& pose = tables::kTreeBranchAPoses[0];
    const auto& outer = state->slots.header(kSlotBossPart0 + 4);
    const auto& inner = state->slots.header(kSlotBossPart0 + 3);
    auto& shot = state->slots.projectiles[0];
    auto& tree = state->level5;

    for (const u8 hits : {1, 2}) {   // the second one on the last frame of the first one's recoil
        tree = {};
        tree.tree_phase = TreePhase::BranchA;
        tree.tree_hits_left = 7;
        tree.tree_step_timer = 200;
        tree.tree_steps_left = 8;
        const auto frame = [&](bool strike) {
            set_slot_frame(sim, kSlotProjectile0, strike ? tables::kProjectileScripts[0] : kSlotFree);
            shot.x = pose[0].x;
            shot.y = pose[0].y;
            update_level5_sequence(sim);
        };
        frame(true);
        for (int n = 0; n < 5; ++n) frame(false);
        frame(hits == 2);
        if (hits == 2) for (int n = 0; n < 6; ++n) frame(false);
        if (tree.tree_hits_left != 7 - hits || outer.is_free() != (hits == 2)) {
            std::printf("%u hits at pose 0 must leave the branch's place for the recoil.\n", hits);
            return 1;
        }
        // Gone for the rest of the wait: weapons and the hero where it was meet nothing.
        state->slots.player.x = pose[0].x;
        state->slots.player.y = pose[0].y;
        set_slot_frame(sim, kSlotPlayer, 9);   // standing
        state->slots.player.vel_y = 0;
        while (tree.tree_step_timer != 0) {
            frame(true);
            if (!outer.is_free() || !inner.is_free() || tree.tree_hits_left != 7 - hits || state->slots.player.vel_y != 0) {
                std::printf("The branch must be gone after %u hits at pose 0.\n", hits);
                return 1;
            }
        }
        state->slots.player.x = 0;
        frame(false);   // the step
        frame(false);
        if (outer.frame != pose[0].frame || inner.frame != pose[1].frame || outer.x != pose[0].x) {
            std::puts("The next step must bring the branch back at pose 0.");
            return 1;
        }
    }
}
