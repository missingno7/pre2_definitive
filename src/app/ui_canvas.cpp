#include "app/ui_canvas.hpp"

#include <algorithm>
#include <cmath>

#include "app/vga_font8x8.hpp"

namespace pre2::app {

void UiCanvas::resize(int width, int height) {
    width_ = std::max(0, width);
    height_ = std::max(0, height);
    pixels_.assign(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_), 0u);
}

void UiCanvas::clear() { std::fill(pixels_.begin(), pixels_.end(), 0u); }

// Straight-alpha "over".
void UiCanvas::blend(int x, int y, u32 c) {
    if (x < 0 || y < 0 || x >= width_ || y >= height_) return;
    u32& d = pixels_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)];
    const u32 sa = c >> 24;
    if (sa == 255 || (d >> 24) == 0) {
        d = c;
        return;
    }
    if (sa == 0) return;
    const u32 da = d >> 24;
    const u32 db = da * (255 - sa) / 255;   // destination weight
    const u32 oa = sa + db;
    const auto ch = [&](int shift) {
        const u32 s = (c >> shift) & 0xFF, t = (d >> shift) & 0xFF;
        return ((s * sa + t * db) / oa) << shift;
    };
    d = (oa << 24) | ch(16) | ch(8) | ch(0);
}

void UiCanvas::fill(Rect r, u32 color) {
    const int x0 = std::max(0, r.x), y0 = std::max(0, r.y);
    const int x1 = std::min(width_, r.x + r.w), y1 = std::min(height_, r.y + r.h);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) blend(x, y, color);
}

void UiCanvas::frame(Rect r, u32 color, int t) {
    fill({r.x, r.y, r.w, t}, color);
    fill({r.x, r.y + r.h - t, r.w, t}, color);
    fill({r.x, r.y + t, t, r.h - 2 * t}, color);
    fill({r.x + r.w - t, r.y + t, t, r.h - 2 * t}, color);
}

void UiCanvas::disc(double cx, double cy, double radius, u32 color) { ring(cx, cy, radius, radius, color); }

void UiCanvas::ring(double cx, double cy, double radius, double thickness, u32 color) {
    if (radius <= 0) return;
    const double inner = std::max(0.0, radius - thickness);
    const int x0 = static_cast<int>(std::floor(cx - radius)), x1 = static_cast<int>(std::ceil(cx + radius));
    const int y0 = static_cast<int>(std::floor(cy - radius)), y1 = static_cast<int>(std::ceil(cy + radius));
    for (int y = std::max(0, y0); y <= std::min(height_ - 1, y1); ++y)
        for (int x = std::max(0, x0); x <= std::min(width_ - 1, x1); ++x) {
            const double dx = x + 0.5 - cx, dy = y + 0.5 - cy;
            const double d2 = dx * dx + dy * dy;
            if (d2 <= radius * radius && d2 >= inner * inner) blend(x, y, color);
        }
}

int UiCanvas::text(int x, int y, std::string_view s, u32 color, int scale) {
    scale = std::max(1, scale);
    int cx = x;
    for (const char ch : s) {
        auto c = static_cast<unsigned char>(ch);
        if (c >= 0x7F || (c < 0x20 && c != 0x10 && c != 0x11 && c != 0x18 && c != 0x19 && c != 0x1E && c != 0x1F)) c = '?';
        const u8* g = kVgaFont8x8[c];
        for (int row = 0; row < 8; ++row)
            for (int col = 0; col < 8; ++col)
                if (g[row] & (0x80u >> col)) fill({cx + col * scale, y + row * scale, scale, scale}, color);
        cx += 8 * scale;
    }
    return cx - x;
}

}  // namespace pre2::app
