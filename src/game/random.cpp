// The random generators (recon c/render.c NextWindRandom, c/sprites.c StepRandomSeed).
#include "game/random.hpp"

#include <bit>

#include "game/sim.hpp"

namespace pre2 {

// Original: NextWindRandom. The four-byte mixing generator. Returns the new WindRandB.
u8 next_wind_random(Sim& g) {
    Rng& r = g.st.rng;
    r.wind_rand_word = static_cast<u16>(r.wind_rand_word + r.wind_rand_a);
    r.wind_rand_a = static_cast<u8>(r.wind_rand_a + 3 + (r.wind_rand_word >> 8));
    r.wind_rand_b = static_cast<u8>(2 * (r.wind_rand_b + r.wind_rand_c) + r.wind_rand_a);
    r.wind_rand_c = static_cast<u8>(r.wind_rand_c ^ r.wind_rand_a ^ r.wind_rand_b);
    return r.wind_rand_b;
}

// Original: StepRandomSeed.
u16 step_random_seed(Sim& g) {
    g.st.rng.random_seed = std::rotr(static_cast<u16>(g.st.rng.random_seed + 0x9248), 3);
    return g.st.rng.random_seed;
}

}  // namespace pre2
