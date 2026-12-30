#include "app/game_session.hpp"
#include <algorithm>
#include <cstdio>

using namespace pre2;

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    assets::FolderSource source(argv[1]);
    assets::AssetStore store(source);
    auto level = store.load_level(0);
    app::SessionOptions options;
    options.direct_start = Game::DirectStart{0, false};
    auto session = std::make_unique<app::GameSession>(argv[1], app::program_config(), options);
    std::vector<u8> sheet(512 * 512);
    for (int y = 0; y < 512; ++y)
        for (int x = 0; x < 512; ++x)
            sheet[y * 512 + x] = level.tiles.graphic[y / 32 * 16 + x / 32].pixels[y / 2 % 16 * 16 + x / 2 % 16];
    if (session->set_tiles(0, 511, sheet) || session->set_tiles(16, 512, sheet) ||
        session->set_tiles(0, 512, std::vector<u8>(512 * 512, 16))) return 2;
    if (!session->set_tiles(0, 512, sheet)) return 3;
    if (session->set_tiles(0, 511, sheet)) return 11;  // reject reload without losing the last good sheet
    int samples = 0;
    for (int i = 0; i < 1000 && samples < 36; ++i) {
        session->advance(LogicalDuration::from_ns(50'000'000));
        const auto& scene = session->game().scene();
        if (scene.kind != SceneKind::Gameplay || scene.sim_frame < 5) continue;

        const auto now = session->game().now();
        render::PresenterSettings settings;
        if (samples % 2) {
            settings.width = 426;
            settings.interpolation = settings.smooth_fades = true;
        }
        session->set_presentation(settings);
        auto base = session->frame();
        std::vector<u32> pixels(base.xrgb.begin(), base.xrgb.end());
        settings.tile_levels = 1;
        session->set_presentation(settings);
        auto hd = session->frame();
        if (hd.density == 1) continue;
        if (hd.width != 2 * base.width || hd.height != 2 * base.height) return 4;
        for (int y = 0; y < hd.height; ++y)
            for (int x = 0; x < hd.width; ++x)
                if (hd.xrgb[y * hd.width + x] != pixels[y / 2 * base.width + x / 2]) return 5;
        if (session->game().now() != now) return 6;
        ++samples;
    }
    if (samples < 36) {
        std::printf("Only %d samples after %.2f seconds\n", samples, session->game().now().seconds());
        return 7;
    }
    // A real subpixel change must reach the output, even without advancing.
    auto before = session->frame();
    std::vector<u32> expected(before.xrgb.begin(), before.xrgb.end());
    for (int y = 0; y < 512; ++y)
        for (int x = 0; x < 512; x += 2)
            sheet[y * 512 + x] ^= 15;
    if (!session->set_tiles(0, 512, sheet)) return 8;
    auto after = session->frame();
    int changed = 0;
    for (int y = 0; y < after.height; ++y)
        for (int x = 0; x < after.width; ++x) {
            auto pos = y * after.width + x;
            if (after.xrgb[pos] == expected[pos]) continue;
            if (x % 2 || y >= 352) return 9;
            ++changed;
        }
    std::printf("%d exact frames, %d changed subpixels, HUD unchanged\n", samples, changed);
    if (!changed) return 10;

    int loads = 0;
    auto lazy = std::make_unique<app::GameSession>(argv[1], app::program_config(), options);
    lazy->set_tile_source(0xffff, [&](int n, int& side) {
        ++loads;
        side = 512;
        return n == 0 ? sheet : std::vector<u8>{};
    });
    for (int i = 0; i < 1000 && lazy->game().now() < session->game().now(); ++i)
        lazy->advance(LogicalDuration::from_ns(50'000'000));
    render::PresenterSettings settings;
    if (lazy->frame().density != 1 || loads != 0) return 12;
    settings.tile_levels = 0xffff;
    lazy->set_presentation(settings);
    if (lazy->frame().density != 2 || loads != 1) return 13;
    settings.width = 426;
    lazy->set_presentation(settings);
    if (lazy->frame().density != 2 || loads != 1) return 14;
    lazy->set_presentation({});
    if (lazy->frame().density != 1) return 15;
    lazy->set_presentation(settings);
    if (lazy->frame().density != 2 || loads != 2) return 16;
    lazy->set_tile_source(1, [&](int, int& side) {
        ++loads;
        side = 512;
        return std::vector<u8>(512 * 512, 16);
    });
    if (lazy->frame().density != 1 || lazy->has_tiles() || loads != 3) return 17;
    settings.width = 320;
    lazy->set_presentation(settings);
    if (lazy->frame().density != 1 || loads != 3) return 18;
    return 0;
}
