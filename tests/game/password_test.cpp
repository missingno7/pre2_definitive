// compute_password_code against the code tables of passwords.md 3 (zero ROM area: seed 0020h with
// CpuClass 3, 2 and 0; blues' seed B297h with class 3), indices 0..19 (stage + 10 * expert).
#include <array>
#include <cstdio>
#include <memory>

#include "game/effects.hpp"
#include "game/sim.hpp"

namespace {

struct Profile {
    const char* name;
    pre2::u16 seed;
    pre2::u8 cpu_class;
    std::array<pre2::u16, 20> codes;   // index 0..9 beginner, 10..19 expert
};

constexpr std::array<Profile, 4> kProfiles = {{
    {"seed 0020h class 3 (reference)", 0x0020, 3,
     {0xA305, 0xA205, 0xA105, 0xA005, 0xA705, 0xA605, 0xA505, 0xA405, 0xAB05, 0xAA05,
      0xA905, 0xA805, 0xAF05, 0xAE05, 0xAD05, 0xAC05, 0xB305, 0xB205, 0xB105, 0xB005}},
    {"seed 0020h class 2", 0x0020, 2,
     {0xD182, 0xD102, 0xD082, 0xD002, 0xD382, 0xD302, 0xD282, 0xD202, 0xD582, 0xD502,
      0xD482, 0xD402, 0xD782, 0xD702, 0xD682, 0xD602, 0xD982, 0xD902, 0xD882, 0xD802}},
    {"seed 0020h class 0", 0x0020, 0,
     {0xB460, 0xB440, 0xB420, 0xB400, 0xB4E0, 0xB4C0, 0xB4A0, 0xB480, 0xB560, 0xB540,
      0xB520, 0xB500, 0xB5E0, 0xB5C0, 0xB5A0, 0xB580, 0xB660, 0xB640, 0xB620, 0xB600}},
    {"seed B297h class 3 (blues)", 0xB297, 3,
     {0xC92E, 0x3471, 0x9FBB, 0x0B06, 0x1C0D, 0x8757, 0xF299, 0x5DE4, 0x6EEB, 0xDA35,
      0x4578, 0xB0C2, 0xC1C9, 0x2D14, 0x985E, 0x03A1, 0x14A8, 0x7FF2, 0xEB3C, 0x5687}},
}};

}  // namespace

int main() {
    auto state = std::make_unique<pre2::GameState>();
    const pre2::SimAssets assets{};
    pre2::StepOutput out;
    int failures = 0;
    for (const Profile& p : kProfiles) {
        pre2::GameConfig cfg;
        cfg.password_seed = p.seed;
        cfg.cpu_class = p.cpu_class;
        pre2::Sim g{*state, assets, cfg, out};
        for (pre2::u16 index = 0; index < 20; ++index) {
            const pre2::u16 got = pre2::compute_password_code(g, index);
            if (got != p.codes[index]) {
                std::printf("%s, index %u: got %04X, expected %04X\n", p.name, static_cast<unsigned>(index),
                            static_cast<unsigned>(got), static_cast<unsigned>(p.codes[index]));
                ++failures;
            }
        }
    }
    if (failures == 0) std::printf("password codes: all %zu profiles match\n", kProfiles.size());
    return failures == 0 ? 0 : 1;
}
