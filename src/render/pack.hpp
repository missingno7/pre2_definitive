#pragma once
#include "assets/level.hpp"
#include "render/assets.hpp"
#include "render/painted_light.hpp"
#include "game/scene.hpp"
#include "game/scene_asset_keys.hpp"
#include <definitive/pack.hpp>

namespace pre2::render {
using pre2::level_tile_key;
inline constexpr std::uint64_t kWorldMapKey = std::uint64_t{11} << 32;
constexpr std::uint64_t level_backdrop_key(unsigned level) {
    return (std::uint64_t{4} << 32) | level;
}
constexpr std::uint64_t hud_key(HudArt art, unsigned index) {
    return (std::uint64_t{1} << 32) | (std::uint64_t{static_cast<u8>(art)} << 8) | index;
}
constexpr std::uint64_t credits_key(unsigned glyph) { return (std::uint64_t{2} << 32) | glyph; }
constexpr std::uint64_t gorilla_key(unsigned pose) { return (std::uint64_t{5} << 32) | pose; }
using pre2::gorilla_part_key;
def::PackCatalog level_pack(std::span<const assets::LevelAssets> levels, const RenderAssets& assets);

// Indexed art takes `palette`, art with colours of its own the change of `light`.
void composite_art(std::span<u32> picture, int width, int height, const def::ArtPlace& place,
                   const def::Image& art, std::span<const def::Color> palette, const def::ColorShift& light);

struct PackRaster {
    struct Sample {
        const def::Image* art;
        int x, y, width, height, below;
        bool mirrored;
        ArtKind kind;
    };
    const def::ScenePack* pack{};
    double seconds{};
    int density{1};
    std::vector<int> heads;
    std::vector<Sample> samples;

    void reset(std::size_t pixels) {
        density = 1;
        heads.assign(pixels, -1);
        samples.clear();
    }
    void put(int pixel, const def::Image& art, int x, int y, int width, int height, ArtKind kind, bool mirrored = false);
    void composite(int pixel, int scale, std::span<u32> picture, int width, int height,
                   std::span<const def::Color> palette, const PaintedLight& light) const;
};
}
