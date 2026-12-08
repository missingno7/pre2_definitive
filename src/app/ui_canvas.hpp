// A small software canvas for the overlay, the pause dialog and the touch controls: 0xAARRGGBB
// pixels with straight alpha (transparent where nothing is drawn), presented over the game
// picture. Text uses the public-domain VGA 8x8 font (app/vga_font8x8.hpp).
#pragma once

#include <string_view>
#include <vector>

#include "core/int.hpp"

namespace pre2::app {

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

constexpr u32 argb(u32 rgb, u32 alpha = 255) { return (alpha << 24) | (rgb & 0xFFFFFFu); }

class UiCanvas {
public:
    void resize(int width, int height);
    int width() const { return width_; }
    int height() const { return height_; }
    const std::vector<u32>& pixels() const { return pixels_; }
    u32 at(int x, int y) const { return pixels_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)]; }

    void clear();                                   // fully transparent
    void fill(Rect r, u32 color);                   // blended over what is there
    void frame(Rect r, u32 color, int thickness = 1);
    void disc(double cx, double cy, double radius, u32 color);                  // filled circle
    void ring(double cx, double cy, double radius, double thickness, u32 color);
    // Text in the 8x8 font scaled by `scale`; characters outside 0x20..0x7E draw as '?' except
    // the code page 437 symbols below 0x20 (arrows). Returns the advance width.
    int text(int x, int y, std::string_view s, u32 color, int scale = 1);
    static int text_width(std::string_view s, int scale = 1) { return static_cast<int>(s.size()) * 8 * scale; }

private:
    void blend(int x, int y, u32 c);

    int width_ = 0, height_ = 0;
    std::vector<u32> pixels_;
};

}  // namespace pre2::app
