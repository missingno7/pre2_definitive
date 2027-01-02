// Painted art follows the palette (render/painted_light.hpp), with exact effects too. A pack
// paints every picture of the original in the colours of the full light, as straight RGB. The same
// scene is drawn in the live palette and with the pack:
//   - in full light the pack is equal to its art, pixel for pixel;
//   - at every step of the lights going out, and of a fade to black, it is as dark as the live
//     picture, in the play field and in the HUD, far nearer than art left as it is;
//   - black is black.
//
// Usage: pre2-painted-light-test <game-data-folder>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "game/tables/palettes.hpp"
#include "game/tables/sprites.hpp"
#include "render/pack.hpp"
#include "render/presenter.hpp"
#include "runtime/game.hpp"

using namespace pre2;

namespace {

using Inks = std::array<assets::Rgb6, 16>;
int failures = 0;

template <class Palette> Inks inks(const Palette& from) {
    Inks out;
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = {from[i].r, from[i].g, from[i].b};
    return out;
}

// Every component `steps` units nearer to its target (StepPaletteFade).
Inks faded(const Inks& from, const Inks& to, int steps) {
    Inks out;
    const auto move = [&](u8 a, u8 b) { return static_cast<u8>(a + std::clamp(b - a, -steps, steps)); };
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = {move(from[i].r, to[i].r), move(from[i].g, to[i].g), move(from[i].b, to[i].b)};
    return out;
}

def::PackLayer painted(const def::PackCatalog& catalog, const Inks& full) {
    def::PackLayer layer;
    for (const auto& [key, original] : catalog.items()) {
        if (original.frames.empty() || original.kind == def::PackKind::music || original.kind == def::PackKind::sound) continue;
        auto item = original;
        for (auto& frame : item.frames) {
            std::vector<def::Color> pixels;
            for (int y = 0; y < 2 * frame->height(); ++y)
                for (int x = 0; x < 2 * frame->width(); ++x) {
                    const int ink = frame->indices()[y / 2 * frame->width() + x / 2];
                    auto colour = render::display_color(full[ink]);
                    colour.a = frame->pixel(x / 2, y / 2).a;
                    pixels.push_back(colour);
                }
            frame = std::make_shared<def::Image>(2 * frame->width(), 2 * frame->height(), std::move(pixels));
        }
        layer.replacements.emplace(key, std::move(item));
    }
    return layer;
}

struct Error {
    double mean = 0;
    int largest = 0;
};
Error difference(const std::vector<u32>& live, const std::vector<u32>& art, int width, int from, int to) {
    Error e;
    for (int y = from; y < to; ++y)
        for (int x = 0; x < width; ++x) {
            int worst = 0;
            for (const int shift : {0, 8, 16})
                worst = std::max(worst, std::abs(int(live[y * width + x] >> shift & 255) - int(art[(2 * y * width + x) * 2] >> shift & 255)));
            e.largest = std::max(e.largest, worst);
            e.mean += worst;
        }
    e.mean /= double(width) * (to - from);
    return e;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    assets::FolderSource source(argv[1]);
    assets::AssetStore store(source);
    std::vector<assets::LevelAssets> levels;
    for (int i = 0; i < 16; ++i) levels.push_back(store.load_level(i));
    const render::SpriteSource sprites(store.assets().sprites);
    const render::PresenterAssets pa{&store.assets(), levels, &sprites};
    const auto catalog = render::level_pack(levels, {pa.game, nullptr, pa.sprites});
    auto presenter = std::make_unique<render::Presenter>(pa);
    render::RgbFrame live, art, plain;
    def::ScenePack pack;
    LogicalTime now = LogicalDuration::from_ns(1);

    const auto check = [&](Scene& scene, const char* name, const Inks& full, const Inks& dark, double allowed) {
        const auto layer = painted(catalog, full);
        pack.use(&catalog, std::span(&layer, 1));
        render::PresenterSettings settings;
        settings.tile_levels = 1u << scene.level;
        const auto draw = [&](const Inks& palette) {
            std::ranges::copy(palette, scene.palette.begin());
            now = now + LogicalDuration::from_ns(40'000'000);
            presenter->push(scene, now);
            presenter->render(now, render::PresenterSettings{}, live);
            if (presenter->render(now, settings, art, &pack) != 2) ++failures, std::printf("FAIL %s: no pack\n", name);
        };
        draw(full);
        if (difference(live.xrgb, art.xrgb, 320, 0, 200).largest) ++failures, std::printf("FAIL %s: full light is not the art\n", name);
        plain = art;
        draw({});
        if (std::ranges::any_of(art.xrgb, [](u32 c) { return c != 0xFF000000u; })) ++failures, std::printf("FAIL %s: black is not black\n", name);
        Error field, hud, left;
        for (int steps = 1; steps < 64; ++steps) {
            const auto now_shown = faded(full, dark, steps);
            draw(now_shown);
            const auto a = difference(live.xrgb, art.xrgb, 320, 0, 176), b = difference(live.xrgb, art.xrgb, 320, 176, 200);
            left = difference(live.xrgb, plain.xrgb, 320, 0, 200);
            if (a.mean > field.mean) field = a;
            if (b.mean > hud.mean) hud = b;
            if (now_shown == dark) break;
        }
        std::printf("%s: field %.1f (largest %d), last rows %.1f (largest %d), art left alone %.1f\n", name, field.mean, field.largest, hud.mean,
                    hud.largest, left.mean);
        if (field.mean > allowed || hud.mean > allowed || 3 * field.mean > left.mean) ++failures, std::printf("FAIL %s: too far from the live picture\n", name);
    };

    for (const u8 level : {0, 1, 3, 7}) {
        Game::Options options;
        options.direct_start = Game::DirectStart{level, false};
        Game game(store, GameConfig{}, options);
        while (game.now().seconds() < 30 && game.scene().sim_frame < 20) game.advance(LogicalDuration::from_ns(20'000'000));
        auto scene = std::make_unique<Scene>(game.scene());
        if (scene->kind != SceneKind::Gameplay || !scene->game.world_valid() || scene->transition.kind != TransitionKind::None) return 2;
        const auto full = inks(levels[level].info.palette);
        if (!std::equal(full.begin(), full.end(), scene->palette.begin())) return 3;
        char name[32];
        std::snprintf(name, sizeof name, "level %d, dark", level + 1);
        check(*scene, name, full, inks(tables::kDarkPalette), 20);
        std::snprintf(name, sizeof name, "level %d, black", level + 1);
        check(*scene, name, full, {}, 20);
    }
    auto map = std::make_unique<Scene>();
    map->kind = SceneKind::Screen;
    map->blank = false;
    map->screen.kind = ScreenKind::Scroll;
    map->screen.scroll.x = 200;
    map->screen.scroll.marker_x = 300;
    map->screen.scroll.marker_y = 90;
    map->screen.scroll.marker_frame = tables::kMapMarkerFrame;
    check(*map, "world map, black", inks(tables::kWorldMapPalette), {}, 20);
    std::printf(failures ? "FAILED (%d)\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
