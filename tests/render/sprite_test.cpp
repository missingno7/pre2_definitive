#include "render/blit.hpp"
#include <algorithm>
#include <cstdio>
#include <vector>

using namespace pre2;

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    assets::FolderSource source(argv[1]);
    assets::AssetStore store(source);
    const auto& sheet = store.assets().sprites;
    const render::SpriteSource original(sheet);
    const render::RenderAssets assets{&store.assets(), nullptr, &original};
    constexpr int width = 322, height = 176;
    std::vector<u8> expected(width * height), actual(expected);
    unsigned direct = 0, exceptional = 0;
    for (std::size_t i = 0; i < original.frame_count(); ++i) {
        render::Cel cel{};
        SceneSprite sprite{};
        sprite.frame = static_cast<u16>(i);
        if (!render::cel_for(assets, sprite.frame, cel)) return 3;
        for (auto pass : {SpritePass::Normal, SpritePass::Black, SpritePass::Flash}) {
            sprite.pass = pass;
            for (bool mirror : {false, true}) {
                sprite.mirror = mirror;
                for (int shift = 0; shift < 8; ++shift) {
                    for (int x : {8 + shift, -8 + shift, -cel.w + shift, width - cel.w + shift}) {
                        const int y = shift % 3 == 0 ? 1 : shift % 3 == 1 ? -cel.h / 2 : height - cel.h / 2;
                        const u8 seed = shift % 2 == 0 ? 0x05 : 0xfa;
                        std::fill(expected.begin(), expected.end(), seed);
                        std::fill(actual.begin(), actual.end(), seed);
                        render::Canvas reference{expected.data(), width, height};
                        render::Canvas target{actual.data(), width, height};
                        if (!render::draw_indexed(sprite, cel, sheet, x, y, height, target)) {
                            if (actual != expected) return 4;
                            ++exceptional;
                            continue;
                        }
                        ++direct;
                        render::draw_sprite(sprite, cel, x, y, width, height, reference);
                        if (actual != expected) {
                            const auto at = std::mismatch(expected.begin(), expected.end(), actual.begin()).first;
                            std::fprintf(stderr, "frame=%zu pass=%d mirror=%d at=(%d,%d) pixel=%zu\n",
                                         i, int(pass), int(mirror), x, y, std::size_t(at - expected.begin()));
                            return 1;
                        }
                    }
                }
            }
        }
    }
    std::printf("%zu frames, %u direct comparisons, %u original fallbacks\n",
                original.frame_count(), direct, exceptional);
    // Each admitted sheet has 460 frames. Protect the fast path against a
    // change that silently routes more comparisons through the reference.
    return original.frame_count() == 460 && direct == 71760 && exceptional == 16560 ? 0 : 5;
}
