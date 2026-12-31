#pragma once
#include "assets/level.hpp"
#include "render/assets.hpp"
#include "game/scene.hpp"
#include <definitive/pack.hpp>

namespace pre2::render {
constexpr std::uint64_t level_tile_key(unsigned level, unsigned tile) {
    return (std::uint64_t{3} << 32) | (level << 8) | tile;
}
constexpr std::uint64_t level_backdrop_key(unsigned level) {
    return (std::uint64_t{4} << 32) | level;
}
constexpr std::uint64_t hud_key(HudArt art, unsigned index) {
    return (std::uint64_t{1} << 32) | (std::uint64_t{static_cast<u8>(art)} << 8) | index;
}
constexpr std::uint64_t credits_key(unsigned glyph) { return (std::uint64_t{2} << 32) | glyph; }
constexpr std::uint64_t gorilla_key(unsigned pose) { return (std::uint64_t{5} << 32) | pose; }
constexpr std::uint64_t gorilla_part_key(unsigned role, unsigned frame) {
    return (std::uint64_t{6} << 32) | (role << 16) | frame;
}
def::PackCatalog level_pack(std::span<const assets::LevelAssets> levels, const RenderAssets& assets);

struct PackRaster {
    struct Sample {
        const def::Image* art;
        int x, y, width, height, below;
        bool mirrored;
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
    void put(int pixel, const def::Image& art, int x, int y, int width, int height, bool mirrored = false);
    def::Color color(int pixel, int dx, int dy, int scale, def::Color base,
                     std::span<const def::Color> palette) const;
};
}
