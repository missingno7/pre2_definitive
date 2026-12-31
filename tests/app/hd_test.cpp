#include "app/game_session.hpp"
#include "game/boss_internal.hpp"
#include "game/levels.hpp"
#include "game/tables/boss.hpp"
#include <algorithm>
#include <cstdio>

using namespace pre2;

bool gorilla_pack(const char* directory, const def::PackCatalog& catalog) {
    assets::FolderSource source(directory);
    assets::AssetStore store(source);
    const render::SpriteSource sprites(store.assets().sprites);
    const auto level = store.load_level(kLevelGorilla);
    const render::RenderAssets assets{&store.assets(), &level, &sprites};
    const auto key = render::gorilla_key(0);
    const auto* declaration = catalog.find(key);
    if (!declaration || !catalog.find("player/run") || !catalog.find("caption/glyph-0")) return false;
    def::PackLayer layer;
    auto& item = layer.replacements[key] = *declaration;
    const def::Color ink{240, 16, 96};
    item.frames = {std::make_shared<def::Image>(2 * item.width, 2 * item.height,
                   std::vector<def::Color>(4 * item.width * item.height, ink))};
    def::ScenePack pack;
    pack.use(&catalog, std::span(&layer, 1));
    render::GameplayLayers layers;
    layers.pack.pack = &pack;
    auto scene = std::make_unique<Scene>();
    scene->kind = SceneKind::Gameplay;
    scene->blank = false;
    scene->game.surface = Surface::Cleared;
    constexpr i16 x = 160, y = 110;
    constexpr auto order = tables::kBossOpTable[0].slot_part;
    const auto pose = boss_detail::compute_gorilla_pose(0, x, y, false, false);
    for (auto role = order.rbegin(); role != order.rend(); ++role) {
        const auto& part = pose[*role];
        const auto frame = frame_number(part.frame);
        const auto& cel = store.assets().sprites[frame];
        SceneSprite sprite;
        sprite.slot = static_cast<u16>(scene->game.sprites.size());
        sprite.frame = frame;
        sprite.gorilla_part = *role;
        sprite.mirror = frame_mirrored(part.frame);
        sprite.world_x = part.x;
        sprite.world_y = part.y;
        sprite.screen_x = static_cast<i16>(part.x - cel.hot_x_for(sprite.mirror));
        sprite.screen_y = static_cast<i16>(part.y + cel.hot_y - cel.height);
        scene->game.sprites.push_back(sprite);
    }
    render::IndexedFrame native, probe;
    render::render_gameplay(*scene, assets, {}, probe, &layers);
    const int origin = (y - item.pivot_y) * kScreenWidth + x - item.pivot_x;
    if (layers.pack.density != 2 || layers.pack.heads[origin] < 0 ||
        layers.pack.color(origin, 1, 1, 2, {}, {}) != ink ||
        layers.pack.samples.size() != std::size_t(item.width * item.height)) return false;

    SceneDot dot;
    dot.x = x;
    dot.y = y;
    dot.before_sprite = 2;
    scene->game.dots.push_back(dot);
    render::render_gameplay(*scene, assets, {}, probe, &layers);
    render::render_gameplay(*scene, assets, {}, native);
    return layers.pack.samples.empty() && probe.pixels == native.pixels;
}

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    app::SessionOptions options;
    options.direct_start = Game::DirectStart{0, false};
    auto session = std::make_unique<app::GameSession>(argv[1], app::program_config(), options);
    const auto catalog = session->pack_catalog();
    if (!gorilla_pack(argv[1], catalog)) return 16;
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
