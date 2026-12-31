#include "app/game_session.hpp"
#include <algorithm>
#include <cstdio>

using namespace pre2;

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    app::SessionOptions options;
    options.direct_start = Game::DirectStart{0, false};
    auto session = std::make_unique<app::GameSession>(argv[1], app::program_config(), options);
    const auto catalog = session->pack_catalog();
    const auto make_layer = [&](bool changed, bool backdrop_only = false) {
        def::PackLayer layer;
        for (const auto& [key, original] : catalog.items()) {
            if (!original.name.starts_with("level-1/")) continue;
            if (backdrop_only && original.kind != def::PackKind::layer) continue;
            auto item = original;
            const auto& base = *item.frames.front();
            const auto indices = base.indices();
            const auto palette = base.palette();
            std::vector<u8> pixels;
            for (int y = 0; y < item.height * 2; ++y)
                for (int x = 0; x < item.width * 2; ++x) {
                    const auto ink = indices[y / 2 * item.width + x / 2];
                    pixels.push_back(changed && x % 2 == 0 ? ink ^ 15 : ink);
                }
            item.frames = {std::make_shared<def::Image>(item.width * 2, item.height * 2, std::move(pixels),
                                                       std::vector<def::Color>(palette.begin(), palette.end()))};
            layer.replacements.emplace(key, std::move(item));
        }
        return layer;
    };
    session->use_pack({make_layer(false)});
    int samples = 0;
    for (int i = 0; i < 1000 && samples < 36; ++i) {
        session->advance(LogicalDuration::from_ns(50'000'000));
        const auto& scene = session->game().scene();
        if (scene.kind != SceneKind::Gameplay || scene.sim_frame < 5) continue;
        const auto objects = scene.objects();
        const bool native_player = std::ranges::any_of(scene.game.sprites, [](const auto& sprite) {
            return sprite.slot == kSlotPlayer;
        });
        const bool shared_player = std::ranges::any_of(objects.objects(), [](const auto& object) {
            return object.role == "player";
        });
        if (objects.epoch() != scene.level_epoch || native_player != shared_player)
            return 15;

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
    session->use_pack({make_layer(true)});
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

    session->use_pack({make_layer(true, true)});
    if (session->frame().density != 2) return 12;
    session->use_pack({});
    if (session->frame().density != 1 || session->has_tiles()) return 13;
    return 0;
}
