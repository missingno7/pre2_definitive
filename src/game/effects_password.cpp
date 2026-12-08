// Effects: the level code (recon c/effects.c ComputePasswordCode; passwords.md 1-3).
#include "game/effects.hpp"

#include "game/sim.hpp"

namespace pre2 {

// ComputePasswordCode (cs:932F): rol16(((value XOR 55A3h) * BiosSeed) mod 10000h, CpuClass).
// BiosSeed is the fold of the machine's ROM bytes, computed once per run; here it is the
// configured profile cfg.password_seed (reference 0020h, the zero-ROM fallback; unresolved.md
// M1), so the BiosSeedReady cache and the ROM walk have no state to keep.
u16 compute_password_code(Sim& g, u16 value) {
    const u16 ax = static_cast<u16>(static_cast<u32>(value ^ 0x55A3u) * g.cfg.password_seed);
    return rol16(ax, g.cfg.cpu_class);
}

}  // namespace pre2
