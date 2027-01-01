#include "render/regions.hpp"

#include <algorithm>

#include "game/levels.hpp"
#include "render/faithful.hpp"

namespace pre2::render {

namespace {

double clamp(double x, double lo, double hi) { return x < lo ? lo : x > hi ? hi : x; }

}  // namespace

// pre2_region_for_view (level_regions.c).
AuthoredRegion region_for_view(const Scene& scene) {
    const GameplayScene& v = scene.game;
    const unsigned level = scene.level < tables::kLevelMapRowsTable.size() ? scene.level : 0;
    AuthoredRegion r;
    r.bounds = {0, (v.authored_camera_limit_column + 20) * 16, 0,
                (v.map ? v.map->rows : tables::kLevelMapRowsTable[level]) * 16};
    r.id = static_cast<u16>(level);
    if (level == kLevelTower) {
        if (!v.level_flags.follows_horizontally()) {
            r.bounds.x1 = kViewWidth;   // the tower: columns 0..19, horizontal follow disabled
        } else {
            // The lower encounter (TryCaveTrigger cleared flags 02h/04h): its art band, full
            // MapRows height (arrival row 114 is not a top clamp).
            r.bounds = {35 * 16, 66 * 16, 0, 128 * 16};
            r.id = 80;
        }
        return r;
    }
    if (backing_end_column(level) == 20) {
        r.bounds.x1 = kViewWidth;   // 9: panel graphics beyond column 20; 14: a 20-column vertical band
        return r;
    }
    if (level == kLevelGorillaPart2 && !v.room) {
        // LEVELE content mask: the pillars' base row 21; their staging banks and the bonus
        // rooms (row 27 on) lie below.
        r.bounds.y1 = 21 * 16;
    }
    if (v.room) {
        r.bounds = {v.camera_x, v.camera_x + kViewWidth, v.camera_y, v.camera_y + kViewHeight};
        r.id = 81;
        r.fixed_screen = true;
        if (v.locked_arrival) {
            // Keep the original self-test's region numbers for the known arrivals.
            constexpr int arrivals[][3] = {{0, 0x00dc, 18}, {0, 0x0065, 22}, {1, 0x006b, 28},
                {6, 0x00dc, 39}, {6, 0x0065, 43}, {13, 0x1b19, 57}, {13, 0x1b00, 58}, {13, 0x1b33, 59}};
            const int camera = (v.camera_y / 16) * 256 + v.camera_x / 16;
            for (const auto& arrival : arrivals)
                if (level == unsigned(arrival[0]) && camera == arrival[1]) r.id = static_cast<u16>(arrival[2]);
        }
    } else if (!v.level_flags.follows_horizontally()) {
        // UpdateCameraScroll mask 02h locks X only.
        r.bounds.x0 = v.camera_x;
        r.bounds.x1 = v.camera_x + kViewWidth;
        r.id = 83;
    } else {
        // ScrollViewRight's conditional 236 fallback: within the header's aperture the header
        // limit bounds the region; a camera published beyond it keeps only its own aperture.
        const i32 sw = std::max<i32>(v.view_width, kViewWidth);
        const i32 header = (v.camera_limit_column + 20) * 16;
        if (v.camera_x + sw <= header && header < r.bounds.x1) r.bounds.x1 = header;
        if (v.camera_x + sw > r.bounds.x1) {
            r.bounds = {v.camera_x, v.camera_x + sw, v.camera_y, v.camera_y + kViewHeight};
            r.id = 82;
        }
    }
    return r;
}

// pre2_present_window (present_motion.c).
PresentWindow present_window(const Scene& scene, double x, double y, int w, int h) {
    const GameplayScene& v = scene.game;
    PresentWindow out;
    out.region = region_for_view(scene);
    const WorldRect b = out.region.bounds;
    if (w == kViewWidth && h == kViewHeight && x == v.camera_x && y == v.camera_y &&
        (x < b.x0 || x + w > b.x1 || y < b.y0 || y + h > b.y1)) {
        out.x = x;
        out.y = y;
        out.visible = {v.camera_x, v.camera_x + kViewWidth, v.camera_y, v.camera_y + kViewHeight};
        return out;
    }
    const int bounds_w = b.x1 - b.x0, bounds_h = b.y1 - b.y0;
    out.x = bounds_w < w ? b.x0 - (w - bounds_w) / 2.0 : clamp(x, b.x0, b.x1 - w);
    out.y = bounds_h < h ? b.y0 - (h - bounds_h) / 2.0 : clamp(y, b.y0, b.y1 - h);
    // The window as the tile raster places it (faithful.hpp raster_camera).
    const double fx = raster_camera(out.x), fy = raster_camera(out.y);
    out.visible = {static_cast<i32>(std::max<double>(b.x0, fx)), static_cast<i32>(std::min<double>(b.x1, fx + w)),
                   static_cast<i32>(std::max<double>(b.y0, fy)), static_cast<i32>(std::min<double>(b.y1, fy + h))};
    return out;
}

}  // namespace pre2::render
