#include "render/frame.hpp"

namespace pre2::render {

void to_xrgb(const IndexedFrame& frame, std::span<u32> out) {
    const std::size_t n = frame.pixels.size() < out.size() ? frame.pixels.size() : out.size();
    if (frame.blank) {
        for (std::size_t i = 0; i < n; ++i) out[i] = 0xFF000000u;
        return;
    }
    std::array<u32, 256> lut{};
    for (std::size_t i = 0; i < 256; ++i) {
        const assets::Rgb6 c = frame.palette[i];
        lut[i] = 0xFF000000u | static_cast<u32>(expand6(c.r)) << 16 | static_cast<u32>(expand6(c.g)) << 8 | expand6(c.b);
    }
    for (std::size_t i = 0; i < n; ++i) out[i] = lut[frame.pixels[i]];
}

}  // namespace pre2::render
