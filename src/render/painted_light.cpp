#include "render/painted_light.hpp"

#include <algorithm>

#include "game/tables/palettes.hpp"
#include "render/blit.hpp"
#include "render/frame.hpp"

namespace pre2::render {

namespace {

// Colours 0..15 of the picture in full light. False: nothing in it can be replaced.
bool full_light(const Scene& scene, const RenderAssets& assets, std::span<def::Color, 16> out) {
    const auto take = [&](const auto& palette) {
        for (std::size_t i = 0; i < out.size() && i < palette.size(); ++i) out[i] = display_color({palette[i].r, palette[i].g, palette[i].b});
        return true;
    };
    if (scene.kind == SceneKind::Gameplay) return assets.level && take(assets.level->info.palette);
    if (scene.kind != SceneKind::Screen || !assets.game) return false;
    switch (scene.screen.kind) {
    case ScreenKind::TextPage: return take(tables::kStartupDacTable);
    case ScreenKind::Scroll:
        return scene.screen.scroll.screen == ScrollScreen::WorldMap ? take(tables::kWorldMapPalette) : take(tables::kMapScreenPalette);
    case ScreenKind::IntroScene: return take(assets.game->menu2.palette);
    case ScreenKind::GameOver: return take(tables::kGameOverPalette);
    default: return false;
    }
}

// Whose pixels the terrain is made of.
const void* ground_of(const Scene& scene, const RenderAssets& assets) {
    return scene.kind == SceneKind::Gameplay ? static_cast<const void*>(assets.level) : &assets.game->world_map;
}

}  // namespace

// Each colour twice, so that art with more colours than the original keeps to the whole palette;
// the rest in the proportion of the pixels.
PaintedLight::Sample PaintedLight::sample(const Count& pixels) {
    Sample result;
    std::size_t at = 0, sum = 0, all = 0;
    for (std::size_t ink = 0; ink < kInks; ++ink) {
        result[at++] = static_cast<u8>(ink);
        result[at++] = static_cast<u8>(ink);
        all += pixels[ink];
    }
    const std::size_t first = at, rest = result.size() - first;
    for (std::size_t ink = 0; ink < kInks && all; ++ink) {
        sum += pixels[ink];
        while (at < first + sum * rest / all) result[at++] = static_cast<u8>(ink);
    }
    while (at < result.size()) result[at] = static_cast<u8>(at % kInks), ++at;
    return result;
}

void PaintedLight::look_at(const Scene& scene, const RenderAssets& assets) {
    const auto count = [](Count& into, const auto& pixels, std::size_t times = 1) {
        for (const u8 ink : pixels) into[ink % kInks] += times;
    };
    if (const void* ground = ground_of(scene, assets); ground != ground_) {
        ground_ = ground;
        Count pixels{};
        if (scene.kind == SceneKind::Gameplay) {
            count(pixels, assets.level->backdrop.pixels);
            std::array<std::size_t, assets::kTileIdCount> cells{};
            for (const u8 tile : assets.level->file.map) ++cells[tile];
            for (std::size_t tile = 0; tile < cells.size(); ++tile)
                if (assets.level->tiles.tile_class[tile] != assets::kTileTransparent) count(pixels, assets.level->tiles.graphic[tile].pixels, cells[tile]);
        } else {
            count(pixels, assets.game->world_map.image.pixels);
        }
        samples_[static_cast<std::size_t>(ArtKind::Terrain)] = sample(pixels);
    }
    if (looked_) return;
    looked_ = true;
    Count sprites{}, print{};
    for (const auto& frame : assets.game->sprites.frames) count(sprites, frame.pixels);
    sprites[0] = 0;   // transparent
    for (int y = 0; y < HudStrip::art_height(HudArt::Background); ++y)
        for (int x = 0; x < kScreenWidth; ++x) ++print[hud_pixel(assets, HudArt::Background, 0, x, y)];
    samples_[static_cast<std::size_t>(ArtKind::Sprite)] = sample(sprites);
    samples_[static_cast<std::size_t>(ArtKind::Print)] = sample(print);
}

void PaintedLight::update(const Scene& scene, const RenderAssets& assets, std::span<const def::Color, 256> shown) {
    std::array<def::Color, kInks> full{}, now{};
    if (!assets.game || !full_light(scene, assets, full)) {
        shift_ = {};
        full_ = shown_ = {};
        return;
    }
    std::ranges::copy(shown.first<kInks>(), now.begin());
    if (full == full_ && now == shown_ && ground_of(scene, assets) == ground_) return;
    full_ = full;
    shown_ = now;
    shift_ = {};
    if (full == now) return;
    look_at(scene, assets);
    std::array<def::Color, std::tuple_size_v<Sample>> from, to;
    for (std::size_t kind = 0; kind < samples_.size(); ++kind) {
        for (std::size_t i = 0; i < from.size(); ++i) {
            from[i] = full[samples_[kind][i]];
            to[i] = now[samples_[kind][i]];
        }
        shift_[kind] = def::ColorShift::between(from, to);
    }
}

}  // namespace pre2::render
