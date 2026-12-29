#include "render/frame.hpp"

namespace pre2::render {

void to_xrgb(const IndexedFrame& frame, std::span<u32> out) {
    const std::size_t n = frame.pixels.size() < out.size() ? frame.pixels.size() : out.size();
    if (frame.blank) {
        for (std::size_t i = 0; i < n; ++i) out[i] = 0xFF000000u;
        return;
    }
    const auto lut = def::xrgb_table(display_palette(frame.palette));
    for (std::size_t i = 0; i < n; ++i) out[i] = lut[frame.pixels[i]];
}

}  // namespace pre2::render
