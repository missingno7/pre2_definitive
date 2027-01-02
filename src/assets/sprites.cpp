#include "assets/sprites.hpp"

#include <string>
#include <definitive/planar.hpp>

#include "assets/error.hpp"
#include "assets/exe_tables.hpp"
#include "assets/tiles.hpp"

namespace pre2::assets {

namespace {

// The missing tile uses part of a single sprite colour plane as a 16x16 tile.
// The original lookup that selects this slice is documented in proximity-trap-residue.md 7.4.
constexpr std::size_t kTrapTileSpriteFrame = 0x19F;
constexpr std::size_t kTrapTileSpritePlane = 1;
constexpr std::size_t kTrapTileBytesIntoPlane = 43;

}  // namespace

std::size_t sprite_frame_count() { return sizeof(exe::kFrameSize) / 2; }

SpriteSheet decode_sprite_sheet(std::span<const u8> d) {
    SpriteSheet sheet;
    std::size_t pos = 0;
    for (std::size_t f = 0; f < sprite_frame_count(); ++f) {
        SpriteFrame fr;
        fr.width = exe::kFrameSize[2 * f];
        fr.height = exe::kFrameSize[2 * f + 1];
        fr.hot_x = static_cast<i8>(exe::kFrameHot[2 * f]);
        // LoadSpriteSheet: hot Y becomes (height - hot) in 8-bit arithmetic.
        fr.hot_y = static_cast<i8>(static_cast<u8>(fr.height - exe::kFrameHot[2 * f + 1]));
        const std::size_t row = fr.row_bytes();
        const std::size_t plane = row * fr.height;
        if (pos + 4 * plane > d.size()) {
            throw AssetError(AssetError::Kind::Corrupt, "SPRITES.SQZ", "decoded data ends inside frame " + std::to_string(f));
        }
        if (plane)
            fr.pixels = def::unpack_planes(d.subspan(pos, 4 * plane), fr.width, fr.height, 4, static_cast<int>(row));
        if (f == kTrapTileSpriteFrame) {
            const std::size_t tile = pos + kTrapTileSpritePlane * plane + kTrapTileBytesIntoPlane;
            sheet.missing_tile_graphic = decode_tile(d.subspan(tile, kTileBytes));
        }
        pos += 4 * plane;
        sheet.frames.push_back(std::move(fr));
    }
    if (pos != d.size()) {
        throw AssetError(AssetError::Kind::Corrupt, "SPRITES.SQZ",
                         "decoded size " + std::to_string(d.size()) + " differs from the frame table total " + std::to_string(pos));
    }
    return sheet;
}

}  // namespace pre2::assets
