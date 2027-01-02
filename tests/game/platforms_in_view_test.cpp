// At most six platforms of a level can be near one view, wherever they are on their ways: the seven
// render slots of the platforms are enough. In the original a seventh one overwrites its data.
#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <variant>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "game/level.hpp"
#include "game/sim.hpp"

int main(int argc, char** argv) {
    using namespace pre2;
    if (argc != 2) return 2;
    constexpr int kMargin = 31, kFineScroll = 15;
    constexpr int kFrames = 1 << 14;   // more than two turns of every platform
    const assets::FolderSource source(argv[1]);
    const assets::AssetStore store(source);
    auto state = std::make_unique<GameState>();
    auto output = std::make_unique<StepOutput>();
    SimAssets sim_assets{&store.assets()};
    const GameConfig config;
    Sim sim{*state, sim_assets, config, *output};
    struct Way { int left, right, top, bottom; };
    for (u8 level = 0; level < kLevelCount; ++level) {
        const auto loaded = store.load_level(level);
        sim_assets.levels[level] = &loaded;
        load_level(sim, level);
        reset_render_slots(*state);
        state->slots.player.y = -4000;
        auto& platforms = state->live.platforms;
        std::array<Way, assets::kPlatformCount> ways{};
        for (unsigned k = 0; k < platforms.size(); ++k) {
            ways[k] = {platforms[k].x, platforms[k].x, platforms[k].y, platforms[k].y};
            platforms[k].flags |= assets::kPlatformAlways;   // moves without a rider
        }
        state->camera.camera_col = 2000;   // no platform is in view while they move
        for (int frame = 0; frame < kFrames; ++frame) {
            update_platforms(sim);
            for (unsigned k = 0; k < platforms.size(); ++k) {
                Way& way = ways[k];
                way.left = std::min<int>(way.left, platforms[k].x);
                way.right = std::max<int>(way.right, platforms[k].x);
                way.top = std::min<int>(way.top, platforms[k].y);
                way.bottom = platforms[k].falling() ? (state->level.map_rows + 4) * 16 : std::max<int>(way.bottom, platforms[k].y);
            }
        }
        int most = 0;
        for (int y = 0; y <= state->level.map_rows * 16; y += 16) {
            for (int x = 0; x < 256 * 16; x += 16) {
                int near = 0;
                for (unsigned k = 0; k < platforms.size(); ++k) {
                    const Way& way = ways[k];
                    near += !platforms[k].is_free() && way.right >= x - kMargin && way.left <= x + kFineScroll + kClassicViewWidth + kMargin &&
                            way.bottom >= y - kMargin && way.top <= y + kViewHeight + kMargin;
                }
                most = std::max(most, near);
            }
        }
        if (most > 6) {
            std::printf("FAIL: %d platforms can be in one view of level %02X\n", most, level);
            return 1;
        }
    }
}
