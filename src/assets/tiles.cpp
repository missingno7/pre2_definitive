#include "assets/tiles.hpp"

#include <string>
#include <definitive/planar.hpp>

#include "assets/error.hpp"

namespace pre2::assets {

Tile16 decode_tile(std::span<const u8> b) {
    Tile16 t;
    if (b.size() != kTileBytes)
        throw AssetError(AssetError::Kind::Corrupt, "tile", "expected 128 bytes");
    def::unpack_planes_into(b, 16, 16, 4, 2, t.pixels);
    return t;
}

TileSheet decode_tile_sheet(std::span<const u8> d, const char* file_name) {
    if (d.empty() || d.size() % kTileBytes != 0) {
        throw AssetError(AssetError::Kind::Corrupt, file_name,
                         "decoded size " + std::to_string(d.size()) + " is not a multiple of 128");
    }
    return def::planar_tiles<16>(d, 4);
}

}  // namespace pre2::assets
