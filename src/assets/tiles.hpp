// 16x16 tile graphics (assets.md section 7).
#pragma once

#include <span>
#include <vector>

#include "assets/types.hpp"

namespace pre2::assets {

// Bytes per tile graphic in a file: four planes of 16 rows x 2 bytes.
constexpr std::size_t kTileBytes = 128;

// One tile graphic from 128 planar bytes (plane 0..3 = colour bits 0..3, 32 bytes each, MSB leftmost).
Tile16 decode_tile(std::span<const u8> bytes128);

// A file that is a plain sequence of tile graphics: UNION.SQZ (544 shared tiles, TileIndexTable
// values 100h.. address graphic value-100h) and FRONT.SQZ (163 foreground overlay graphics,
// addressed by the per-level TileForegroundGraphic word; colour 0 is transparent when drawn).
struct TileSheet {
    std::vector<Tile16> tiles;
};
TileSheet decode_tile_sheet(std::span<const u8> decoded, const char* file_name);

}  // namespace pre2::assets
