#include "assets/sprites.hpp"

#include <algorithm>
#include <string>

#include "assets/error.hpp"
#include "assets/exe_tables.hpp"

namespace pre2::assets {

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
        const u8* planes[4] = {d.data() + pos, d.data() + pos + plane, d.data() + pos + 2 * plane, d.data() + pos + 3 * plane};
        // Decode with the padded row width, then cut each row to `width` (padding bits are zero).
        const std::size_t padded = row * 8;
        std::vector<u8> tmp(padded * fr.height);
        planar_to_indexed(planes, static_cast<int>(padded), fr.height, static_cast<int>(row), tmp.data());
        fr.pixels.resize(static_cast<std::size_t>(fr.width) * fr.height);
        for (std::size_t y = 0; y < fr.height; ++y) {
            for (std::size_t x = 0; x < fr.width; ++x) fr.pixels[y * fr.width + x] = tmp[y * padded + x];
        }
        pos += 4 * plane;
        sheet.frames.push_back(std::move(fr));
    }
    sheet.raw.assign(d.begin(), d.end());
    if (pos != d.size()) {
        throw AssetError(AssetError::Kind::Corrupt, "SPRITES.SQZ",
                         "decoded size " + std::to_string(d.size()) + " differs from the frame table total " + std::to_string(pos));
    }
    return sheet;
}

std::vector<u8> SpriteSheet::expanded_bytes(std::size_t offset, std::size_t count) const {
    std::vector<u8> out;
    if (raw.empty()) return out;
    out.assign(count, 0);
    std::size_t exp = 0, rawpos = 0;   // start of the current frame in the expanded sheet / in `raw`
    for (const SpriteFrame& fr : frames) {
        const std::size_t plane = static_cast<std::size_t>(fr.row_bytes()) * fr.height;
        if (plane == 0) continue;
        const std::size_t end = exp + 5 * plane;
        if (end > offset && exp < offset + count) {
            for (std::size_t k = std::max(exp, offset); k < std::min(end, offset + count); ++k) {
                const std::size_t block = (k - exp) / plane, at = (k - exp) % plane;
                u8 v;
                if (block == 0) {
                    v = static_cast<u8>(raw[rawpos + at] | raw[rawpos + plane + at] | raw[rawpos + 2 * plane + at] |
                                        raw[rawpos + 3 * plane + at]);
                } else {
                    v = raw[rawpos + (block - 1) * plane + at];
                }
                out[k - offset] = v;
            }
        }
        exp = end;
        rawpos += 4 * plane;
        if (exp >= offset + count) break;
    }
    return out;
}

}  // namespace pre2::assets
