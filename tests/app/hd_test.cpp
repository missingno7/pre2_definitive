#include "app/game_session.hpp"
#include "game/boss_internal.hpp"
#include "game/levels.hpp"
#include "game/tables/boss.hpp"
#include "game/tables/palettes.hpp"
#include "game/tables/sprites.hpp"
#include <algorithm>
#include <cstdio>

using namespace pre2;

bool map_pack(const char* directory, const def::PackCatalog& catalog) {
    const auto* map = catalog.find(render::kWorldMapKey);
    const auto* marker = catalog.find(tables::kMapMarkerFrame);
    if (!map || !marker || map->name != "world-map") return false;
    assets::FolderSource source(directory);
    assets::AssetStore store(source);
    auto presenter = std::make_unique<render::Presenter>(render::PresenterAssets{&store.assets(), {}, nullptr});
    auto scene = std::make_unique<Scene>();
    scene->kind = SceneKind::Screen;
    scene->blank = false;
    scene->screen.kind = ScreenKind::Scroll;
    scene->transition.kind = TransitionKind::MapScroll;
    auto& view = scene->screen.scroll;
    view.screen = ScrollScreen::WorldMap;
    view.marker_x = 425;
    view.marker_y = 70;
    view.marker_frame = tables::kMapMarkerFrame;
    for (std::size_t i = 0; i < tables::kWorldMapPalette.size(); ++i) {
        const auto c = tables::kWorldMapPalette[i];
        scene->palette[i] = {c.r, c.g, c.b};
    }

    constexpr auto start = LogicalDuration::from_ns(100'000'000);
    constexpr auto tick = LogicalDuration::from_ns(16'000'000);
    const auto at = [=](unsigned eighths) {
        return start + render::kPresentationDelay + LogicalDuration::from_ns(tick.to_ns() * eighths / 8);
    };
    const auto blend = [](u32 a, u32 b, unsigned eighths) {
        u32 rgb = 0xFF000000;
        for (int channel : {0, 8, 16})
            rgb |= (((a >> channel & 255) * (8 - eighths) + (b >> channel & 255) * eighths + 4) / 8) << channel;
        return rgb;
    };

    def::PackLayer originals;
    originals.replacements.emplace(map->binding, *map);
    originals.replacements.emplace(marker->binding, *marker);
    def::ScenePack pack;
    render::PresenterSettings settings;
    settings.smooth_transitions = true;
    render::RgbFrame plain, identity, earlier, later, between;
    int pictures = 0;
    for (int x : {9, 500}) {
        presenter->reset();
        view.x = x;
        presenter->push(*scene, start);
        ++view.x;
        presenter->push(*scene, start + tick);
        for (int width : {320, 428}) {
            settings.width = width;
            const int columns = width == 320 ? kClassicScrollWidth : width;
            pack.use(&catalog, std::span(&originals, 1));
            for (unsigned eighths : {0u, 1u, 2u, 4u, 6u, 7u, 8u}) {
                presenter->render(at(eighths), settings, plain);
                if (presenter->render(at(eighths), settings, identity, &pack) != 1 || plain.xrgb != identity.xrgb) {
                    std::printf("Original map pack differs at x=%d width=%d fraction=%u/8\n", x, width, eighths);
                    return false;
                }
                ++pictures;
            }
            for (int density : {1, 2, 3, 4}) {
                def::PackLayer generated = originals;
                auto& background = generated.replacements.at(map->binding);
                const int w = map->width * density, h = map->height * density;
                std::vector<def::Color> pixels;
                pixels.reserve(std::size_t(w) * h);
                for (int row = 0; row < h; ++row)
                    for (int col = 0; col < w; ++col)
                        pixels.push_back({u8(col * 17), u8(row * 13 + col * 3), u8(col * 53)});
                background.frames = {std::make_shared<def::Image>(w, h, std::move(pixels))};
                auto& stage = generated.replacements.at(marker->binding);
                const int mw = stage.width * density, mh = stage.height * density;
                const def::Color ink{246, 17, 81};
                pixels.assign(std::size_t(mw) * mh, ink);
                for (std::size_t i = 1; i < pixels.size(); i += 2) pixels[i].a = 0;
                stage.frames = {std::make_shared<def::Image>(mw, mh, std::move(pixels))};
                pack.use(&catalog, std::span(&generated, 1));
                if (presenter->render(at(0), settings, earlier, &pack) != density ||
                    presenter->render(at(8), settings, later, &pack) != density ||
                    earlier.width != width * density || earlier.xrgb == later.xrgb) {
                    std::printf("Packed map endpoints did not render at x=%d width=%d density=%d\n", x, width, density);
                    return false;
                }
                if (x == 500) {
                    const int marker_x = (view.marker_x - (x - kScreenWidth + kClassicScrollWidth - columns)) * density;
                    const int marker_row = (view.marker_y - 1) * density * earlier.width;
                    if (earlier.xrgb[marker_row + marker_x] != def::xrgb(ink)) return false;
                }
                for (unsigned eighths : {1u, 2u, 4u, 6u, 7u}) {
                    if (presenter->render(at(eighths), settings, between, &pack) != density ||
                        between.width != earlier.width || between.height != earlier.height ||
                        between.xrgb == earlier.xrgb || between.xrgb == later.xrgb) {
                        std::printf("Packed map did not move at x=%d width=%d density=%d fraction=%u/8\n", x, width, density, eighths);
                        return false;
                    }
                    const unsigned shift = eighths * static_cast<unsigned>(density);
                    for (int y = 0; y < between.height; ++y) {
                        const int row = y * between.width;
                        const auto pixel = [&](int px) {
                            return px < columns * density ? earlier.xrgb[row + px] : later.xrgb[row + px - density];
                        };
                        for (int col = 0; col < between.width; ++col) {
                            const int p = col + static_cast<int>(shift / 8);
                            const u32 want = col < columns * density ? blend(pixel(p), pixel(p + 1), shift % 8) :
                                                                        earlier.xrgb[row + col];
                            if (between.xrgb[row + col] != want) {
                                std::printf("Packed map did not translate at x=%d width=%d density=%d fraction=%u/8 pixel=%d,%d\n",
                                            x, width, density, eighths, col, y);
                                return false;
                            }
                        }
                    }
                    ++pictures;
                }
            }
        }
    }
    std::printf("%d exact map pictures at widths 320 and 428, densities 1 to 4\n", pictures);
    return true;
}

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
    std::vector<u32> composed(kScreenWidth * kScreenHeight * 4, 0xFF000000);
    layers.pack.composite(origin, 2, composed, kScreenWidth * 2, kScreenHeight * 2, {}, {});
    const int subpixel = (origin / kScreenWidth * 2 + 1) * kScreenWidth * 2 + (origin % kScreenWidth * 2 + 1);
    if (layers.pack.density != 2 || layers.pack.heads[origin] < 0 ||
        composed[subpixel] != def::xrgb(ink) ||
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
    if (!map_pack(argv[1], catalog)) return 17;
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

    options.camera_debug = true;
    auto debug = std::make_unique<app::GameSession>(argv[1], app::program_config(), options);
    debug->use_pack({make_layer(true, true)});
    for (int i = 0; i < 1000 && debug->game().scene().sim_frame < 5; ++i)
        debug->advance(LogicalDuration::from_ns(50'000'000));
    render::PresenterSettings settings;
    settings.tile_levels = 1;
    for (int width : {320, 428}) {
        settings.width = width;
        settings.interpolation = width > 320;
        settings.hud = width == 320 ? render::HudLayout::Anchored : render::HudLayout::None;
        debug->set_presentation(settings);
        const auto& picture = debug->frame();
        if (picture.density != 2 || picture.width != width * 2 ||
            std::ranges::find(picture.xrgb, 0xFFFF2020u) == picture.xrgb.end()) {
            std::printf("Camera debug or pack missing at width %d\n", width);
            return 18;
        }
    }
    return 0;
}
