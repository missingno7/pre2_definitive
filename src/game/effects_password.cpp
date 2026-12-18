// Effects: the level code (recon c/effects.c ComputePasswordCode; passwords.md 1-3).
#include "game/effects.hpp"

#include "game/sim.hpp"

namespace pre2 {

// ComputePasswordCode: ((value XOR kCodeKey) * BiosSeed) mod 2^16, rotated left by CpuClass.
// BiosSeed is the fold of the machine's ROM bytes, computed once per run; here it is the
// configured profile cfg.password_seed (reference 20h, the zero-ROM fallback; unresolved.md
// M1), so the BiosSeedReady cache and the ROM walk have no state to keep.
u16 compute_password_code(Sim& g, u16 value) {
    constexpr u16 kCodeKey = 0x55A3;
    const u16 scrambled = static_cast<u16>((value ^ kCodeKey) * u32{g.cfg.password_seed});
    return rol16(scrambled, g.cfg.cpu_class);
}

}  // namespace pre2
