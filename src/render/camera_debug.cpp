#include "render/camera_debug.hpp"

#include <algorithm>

namespace pre2::render {

namespace {

constexpr u32 kYellow = 0xFFFFFF00u, kGreen = 0xFF00D000u, kCyan = 0xFF00FFFFu, kMagenta = 0xFFFF00FFu, kWhite = 0xFFFFFFFFu;
constexpr u32 kRed = 0xFFFF2020u, kOrange = 0xFFFF9000u, kLime = 0xFFA0FF40u, kPink = 0xFFFF80C0u;

// Lines clipped to the play field's rows.
struct Plot {
    RgbFrame& f;
    int density;
    int width;
    int rows;
    void px(int x, int y, u32 c) const {
        if (x < 0 || x >= width || y < 0 || y >= rows) return;
        for (int dy = 0; dy < density; ++dy)
            std::fill_n(f.xrgb.data() + std::size_t(y * density + dy) * f.width + x * density, density, c);
    }
    // Every `dash`-th pixel pair left out when dash > 0.
    void hline(int x0, int x1, int y, u32 c, int dash = 0) const {
        if (y < 0 || y >= rows) return;
        for (int x = std::max(x0, 0); x < std::min(x1, width); ++x)
            if (dash == 0 || (x / dash) % 2 == 0) px(x, y, c);
    }
    void vline(int x, int y0, int y1, u32 c, int dash = 0) const {
        if (x < 0 || x >= width) return;
        for (int y = std::max(y0, 0); y < std::min(y1, rows); ++y)
            if (dash == 0 || (y / dash) % 2 == 0) px(x, y, c);
    }
    // The outline of the half-open rectangle [x0, x1) x [y0, y1).
    void rect(int x0, int y0, int x1, int y1, u32 c, int dash = 0) const {
        if (x1 <= x0 || y1 <= y0) return;
        hline(x0, x1, y0, c, dash);
        hline(x0, x1, y1 - 1, c, dash);
        vline(x0, y0, y1, c, dash);
        vline(x1 - 1, y0, y1, c, dash);
    }
};

// World rectangles far outside the picture are clipped before they are converted to int.
int screen(i64 world, int origin) { return static_cast<int>(std::clamp<i64>(world - origin, -100000, 100000)); }

}  // namespace

void draw_camera_debug(const CameraDebug& d, RgbFrame& frame, int density) {
    if (!d.gameplay || frame.width != d.view_w * density || frame.xrgb.size() < static_cast<std::size_t>(frame.width) * static_cast<std::size_t>(frame.height))
        return;
    const Plot p{frame, density, d.view_w, std::min(d.view_h, frame.height / density)};
    const auto world_rect = [&](const WorldRect& r, u32 c, int dash) {
        p.rect(screen(r.x0, d.raster_x), screen(r.y0, d.raster_y), screen(r.x1, d.raster_x), screen(r.y1, d.raster_y), c, dash);
    };
    world_rect(d.bounds, kOrange, 0);
    world_rect(d.sim, kRed, 0);
    for (const CameraDebugSprite& s : d.sprites)
        if (s.w > 0 && s.h > 0) p.rect(s.x, s.y, s.x + s.w, s.y + s.h, s.margin ? kPink : kLime);
    const ModernCameraView& m = d.modern;
    if (m.active) {
        // The controller's dead zone and vertical band are screen values of the simulation's
        // window (whose top-left is world pixel sim.x0, sim.y0); the anchor is a world point.
        const int x0 = screen(d.sim.x0, d.raster_x), y0 = screen(d.sim.y0, d.raster_y);
        p.vline(x0 + m.zone_left, 0, p.rows, kYellow, 3);
        p.vline(x0 + m.zone_right, 0, p.rows, kYellow, 3);
        p.hline(0, p.width, y0 + m.band_top, kGreen);
        p.hline(0, p.width, y0 + m.band_bottom, kGreen);
        const int x = screen(m.anchor_x, d.raster_x), y = screen(m.anchor_y, d.raster_y);
        const u32 c = m.held ? kMagenta : kWhite;
        for (int k = -3; k <= 3; ++k) {
            p.px(x + k, y, c);
            p.px(x, y + k, c);
        }
        // The lead: a cyan tick from the anchor towards where the camera leads.
        p.hline(std::min(x, x + m.lead), std::max(x, x + m.lead) + 1, y - 5, kCyan);
    }
}

}  // namespace pre2::render
