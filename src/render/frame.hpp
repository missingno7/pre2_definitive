// The renderer's output: an indexed picture with the palette in force.
#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <vector>
#include <definitive/palette.hpp>

#include "assets/types.hpp"
#include "core/int.hpp"

namespace pre2::render {

struct IndexedFrame {
    int width = 0;
    int height = 0;
    std::vector<u8> pixels;                      // width * height palette indices, row-major
    std::array<assets::Rgb6, 256> palette{};     // 6-bit DAC entries
    bool blank = false;                          // video output disabled: shown as black

    void resize(int w, int h) {
        width = w;
        height = h;
        pixels.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
    }
    u8& at(int x, int y) { return pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)]; }
    u8 at(int x, int y) const { return pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)]; }
};

// A 6-bit DAC component as 8 bits, (c << 2) | (c >> 4): native/compositor.c expand6
// (pre2_recon 314aa21), the faithful presenter's palette lookup.
using def::expand6;
constexpr def::Color display_color(assets::Rgb6 c) {
    return def::rgb6(c.r, c.g, c.b, def::Expansion::RepeatBits);
}

inline def::Palette display_palette(const std::array<assets::Rgb6, 256>& source) {
    def::Palette result;
    std::transform(source.begin(), source.end(), result.begin(), display_color);
    return result;
}

// 0xFFRRGGBB of every pixel (black when blank). `out` holds width * height entries.
void to_xrgb(const IndexedFrame& frame, std::span<u32> out);

}  // namespace pre2::render
