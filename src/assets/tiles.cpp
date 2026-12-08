#include "assets/tiles.hpp"

#include <string>

#include "assets/error.hpp"

namespace pre2::assets {

Tile16 decode_tile(std::span<const u8> b) {
    Tile16 t;
    const u8* planes[4] = {b.data(), b.data() + 32, b.data() + 64, b.data() + 96};
    planar_to_indexed(planes, 16, 16, 2, t.pixels.data());
    return t;
}

TileSheet decode_tile_sheet(std::span<const u8> d, const char* file_name) {
    if (d.empty() || d.size() % kTileBytes != 0) {
        throw AssetError(AssetError::Kind::Corrupt, file_name,
                         "decoded size " + std::to_string(d.size()) + " is not a multiple of 128");
    }
    TileSheet s;
    s.tiles.reserve(d.size() / kTileBytes);
    for (std::size_t o = 0; o < d.size(); o += kTileBytes) s.tiles.push_back(decode_tile(d.subspan(o, kTileBytes)));
    return s;
}

}  // namespace pre2::assets
