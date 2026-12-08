#include "assets/types.hpp"

namespace pre2::assets {

Palette palette_from_dac(std::span<const u8> bytes, std::size_t count) {
    Palette p(count);
    for (std::size_t i = 0; i < count && 3 * i + 2 < bytes.size(); ++i) {
        p[i] = Rgb6{bytes[3 * i], bytes[3 * i + 1], bytes[3 * i + 2]};
    }
    return p;
}

void planar_to_indexed(const u8* const plane[4], int width, int height, int stride_bytes, u8* out) {
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::size_t o = static_cast<std::size_t>(y) * static_cast<std::size_t>(stride_bytes) +
                                  static_cast<std::size_t>(x >> 3);
            const unsigned bit = 7u - static_cast<unsigned>(x & 7);
            unsigned c = 0;
            for (unsigned p = 0; p < 4; ++p) c |= ((static_cast<unsigned>(plane[p][o]) >> bit) & 1u) << p;
            out[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)] = static_cast<u8>(c);
        }
    }
}

}  // namespace pre2::assets
