// A transition laid over a finished picture in software: what the display does in platform_opening.cpp.
// For captures and comparisons, the program itself does not use it.
#pragma once

#include <cmath>
#include <definitive/screen_effects.hpp>
#include <span>
#include <stdexcept>

#include "core/int.hpp"
#include "core/opening.hpp"

namespace pre2::render {

// `picture` and `kept`: width x height pixels that show columns x rows pixels of the original.
inline void lay_opening(std::span<u32> picture, int width, int height, double columns, double rows, const Opening& opening,
                        std::span<const u32> kept) {
    constexpr u32 kBlack = 0xFF000000u;
    const def::ScreenSize size{width, height, 1};
    if (picture.size() != size.pixels() || (!kept.empty() && kept.size() != picture.size())) throw std::invalid_argument("picture of another size");
    const double across = width / columns, down = height / rows;
    for (const Opening::Bar& bar : opening.bars) {
        const auto edge = [](double at) { return static_cast<int>(std::lround(at)); };
        for (int y = edge(bar.y0 * down); y < edge(bar.y1 * down); ++y)
            for (int x = edge(bar.x0 * across); x < edge(bar.x1 * across); ++x) picture[std::size_t(y) * width + x] = kBlack;
    }
    if (!opening.iris) return;
    const auto inside = [&](double x, double y) {
        return (opening.radius - std::hypot(x / across - opening.x, y / down - opening.y)) * down;
    };
    def::mask_screen(picture, size, inside, [&](std::size_t at) { return kept.empty() ? kBlack : kept[at]; });
}

}  // namespace pre2::render
