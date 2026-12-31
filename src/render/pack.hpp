#pragma once
#include "assets/level.hpp"
#include <definitive/pack.hpp>

namespace pre2::render {
constexpr std::uint64_t level_tile_key(unsigned level, unsigned tile) {
    return (std::uint64_t{3} << 32) | (level << 8) | tile;
}
constexpr std::uint64_t level_backdrop_key(unsigned level) {
    return (std::uint64_t{4} << 32) | level;
}
def::PackCatalog level_pack(std::span<const assets::LevelAssets> levels);
}
