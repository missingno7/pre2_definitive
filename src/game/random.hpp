// The game's two random generators (random.md). Their state is GameState::rng; every draw
// changes it, so the number and the order of the draws are behaviour.
#pragma once

#include "core/int.hpp"

namespace pre2 {

struct Sim;

// The wind generator, which most of the game's chance draws on (the snow, the flies, the
// creatures, the tree's leaves, the pickups a bomb makes, the bonuses' bounce): word += a;
// a += 3 + the high byte of word; b = 2 * (b + c) + a; c ^= a ^ b (bytes wrap). Returns the new b.
// LevelStart re-seeds it (level_start_tail_reset). Original: NextWindRandom.
u8 next_wind_random(Sim& g);

// The seed generator (the flies, the wanderer's moves, the game-over screen): seed = (seed +
// 0x9248) rotated right by 3. Returns the new seed. Never re-seeded. Original: StepRandomSeed.
u16 step_random_seed(Sim& g);

}  // namespace pre2
