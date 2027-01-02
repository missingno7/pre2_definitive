// Sim: what a simulation routine may touch.
//
//   g.st      the GameState (the only mutable game data)
//   g.assets  the immutable decoded data of the game and of every level
//   g.cfg     the GameConfig (reference configuration and named deviations)
//   g.out     the outputs of the current step: audio commands and the Scene
//
// Every simulation routine is a free function taking `Sim& g` first (ARCHITECTURE.md
// "Simulation routines").
#pragma once

#include <array>

#include "assets/level.hpp"
#include "assets/store.hpp"
#include "game/config.hpp"
#include "game/levels.hpp"
#include "game/output.hpp"
#include "game/rule_observation.hpp"
#include "game/state.hpp"

namespace pre2 {

// The decoded files, loaded before the game starts. The original reads them from disk in the
// middle of the program; here a load is a lookup, and what it does to the game state is done
// by the simulation (load_level and friends).
struct SimAssets {
    const assets::GameAssets* game = nullptr;
    std::array<const assets::LevelAssets*, kLevelCount> levels{};
};

class SlotIdentityCheck;

struct Sim {
    GameState& st;
    const SimAssets& assets;
    const GameConfig& cfg;
    StepOutput& out;
    SlotIdentityCheck* slot_identity_check = nullptr;

    void (*observe_rule)(void*, const RuleObservation&, const GameState&) = nullptr;
    void* observer_context = nullptr;

    void report(const auto& event) const {
        if (observe_rule) observe_rule(observer_context, event, st);
    }

    const assets::GameAssets& game_assets() const { return *assets.game; }
    const assets::LevelAssets& level_assets(unsigned level) const { return *assets.levels[level]; }
};

}  // namespace pre2
