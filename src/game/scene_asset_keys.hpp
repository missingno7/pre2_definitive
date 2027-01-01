#pragma once
#include <cstdint>

namespace pre2 {
constexpr std::uint64_t level_tile_key(unsigned level, unsigned tile) {
    return (std::uint64_t{3} << 32) | (level << 8) | tile;
}
constexpr std::uint64_t gorilla_part_key(unsigned role, unsigned frame) {
    return (std::uint64_t{6} << 32) | (role << 16) | frame;
}
}
