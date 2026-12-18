#include "render/regions.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "render/faithful.hpp"

namespace pre2::render {

namespace {

// pre2_recon native/level_regions.c `levels` (LoadLevel headers, build/audit/view_geometry.md):
// only the backing end column is used by the presenter.
constexpr std::array<u16, 16> kBackingEndColumn = {256, 256, 256, 256, 256, 256, 256, 256,
                                                   256, 20,  256, 256, 256, 256, 20,  256};

// level_regions.c presentation_right / presentation_rows: the decoded headers'
// CameraRightLimitCol + 20 and LoadLevel's MapRows, per level (columns, rows).
constexpr std::array<u16, 16> kPresentationRight = {256, 128, 256, 256, 256, 66, 256, 256,
                                                    256, 20,  160, 160, 256, 256, 20, 256};
constexpr std::array<u16, 16> kPresentationRows = {49, 104, 49, 45, 128, 128, 128, 86,
                                                   110, 12, 24, 51, 51, 38, 173, 84};

// level_regions.c cave_regions: the shipped TryCaveTrigger records (level, follow gate,
// source cell, arrival camera, destination cell; cell words are row << 8 | column) and the
// ordinal that identifies the region. Only gate != 0 records are rooms; their bounds are the
// 320x176 arrival aperture.
struct CaveRecord {
    u8 level, gate;
    u16 source, camera, destination;
    u16 ordinal;
};
constexpr CaveRecord kCaves[] = {
    {0x00, 0, 0x2725, 0x2440, 0x2e4c, 16}, {0x00, 0, 0x07e5, 0x19dc, 0x20e4, 17},
    {0x00, 1, 0x21e4, 0x00dc, 0x07e5, 18}, {0x00, 0, 0x0836, 0x2672, 0x2c7e, 19},
    {0x00, 0, 0x2e7e, 0x0032, 0x0636, 20}, {0x00, 0, 0x076e, 0x1ec7, 0x22d1, 21},
    {0x00, 1, 0x24d1, 0x0065, 0x056e, 22}, {0x00, 0, 0x220f, 0x1bdb, 0x1fe4, 23},
    {0x01, 0, 0x0526, 0x5767, 0x5b6f, 24}, {0x01, 0, 0x0875, 0x5965, 0x5e6f, 25},
    {0x01, 0, 0x3537, 0x4e19, 0x5223, 26}, {0x01, 0, 0x0874, 0x5767, 0x5e6f, 27},
    {0x01, 1, 0x5f6f, 0x006b, 0x0874, 28}, {0x01, 0, 0x253c, 0x3a01, 0x410c, 29},
    {0x01, 0, 0x1533, 0x0200, 0x0703, 30}, {0x02, 0, 0x1f0e, 0x0257, 0x045e, 31},
    {0x02, 0, 0x2a38, 0x2677, 0x2e7f, 32}, {0x04, 0, 0x6b12, 0x651f, 0x6c27, 33},
    {0x04, 0, 0x7bf0, 0x00e7, 0x07f0, 34}, {0x04, 0, 0x5adb, 0x42d2, 0x43db, 35},
    {0x05, 0, 0x7e0f, 0x7223, 0x7925, 36}, {0x06, 0, 0x2725, 0x2440, 0x2e4c, 37},
    {0x06, 0, 0x07e5, 0x19dc, 0x20e4, 38}, {0x06, 1, 0x21e4, 0x00dc, 0x07e5, 39},
    {0x06, 0, 0x0836, 0x2672, 0x2c7e, 40}, {0x06, 0, 0x2e7e, 0x0032, 0x0636, 41},
    {0x06, 0, 0x076e, 0x1ec7, 0x22d1, 42}, {0x06, 1, 0x24d1, 0x0065, 0x056e, 43},
    {0x06, 0, 0x220f, 0x1bdb, 0x1fe4, 44}, {0x07, 0, 0x2709, 0x4169, 0x456f, 45},
    {0x07, 0, 0x456f, 0x1a04, 0x1d07, 46}, {0x07, 0, 0x0e09, 0x2b74, 0x3178, 47},
    {0x07, 0, 0x3477, 0x030a, 0x0813, 48}, {0x08, 0, 0x55cd, 0x5cec, 0x63f2, 49},
    {0x08, 0, 0x07f5, 0x0310, 0x0918, 50}, {0x08, 0, 0x2c59, 0x5ed0, 0x61d9, 51},
    {0x08, 0, 0x55cc, 0x5eec, 0x62f2, 52}, {0x0d, 0, 0x1305, 0x09c1, 0x12cc, 53},
    {0x0d, 0, 0x2433, 0x0ac2, 0x11cb, 54}, {0x0d, 0, 0x2419, 0x0a7f, 0x1189, 55},
    {0x0d, 0, 0x2400, 0x0914, 0x121e, 56}, {0x0d, 1, 0x1389, 0x1b19, 0x2319, 57},
    {0x0d, 1, 0x131e, 0x1b00, 0x2201, 58}, {0x0d, 1, 0x13cc, 0x1b33, 0x2234, 59},
};

// LevelFlags bit 1: the camera does not follow horizontally.
constexpr u8 kLevelFlagNoHorizontalFollow = 0x02;

double clamp(double x, double lo, double hi) { return x < lo ? lo : x > hi ? hi : x; }

}  // namespace

int backing_end_column(int level) { return kBackingEndColumn[static_cast<std::size_t>(level >= 0 && level < 16 ? level : 0)]; }

// pre2_region_for_view (level_regions.c).
AuthoredRegion region_for_view(const Scene& scene) {
    const GameplayScene& v = scene.game;
    const std::size_t level = scene.level < 16 ? scene.level : 0;
    AuthoredRegion r;
    r.bounds = {0, kPresentationRight[level] * 16, 0, kPresentationRows[level] * 16};
    r.id = static_cast<u16>(level);
    r.proven_extent = true;
    if (v.map) r.bounds.y1 = v.map->rows * 16;
    if (level == 5) {
        if (v.level_flags & kLevelFlagNoHorizontalFollow) {
            r.bounds.x1 = kViewWidth;   // the tower: columns 0..19, horizontal follow disabled
        } else {
            // The lower encounter (TryCaveTrigger cleared flags 02h/04h): its art band, full
            // MapRows height (arrival row 114 is not a top clamp).
            r.bounds = {35 * 16, 66 * 16, 0, 128 * 16};
            r.id = 80;
            r.proven_extent = false;
        }
        return r;
    }
    if (level == 9 || level == 14) {
        r.bounds.x1 = kViewWidth;   // 9: panel graphics beyond column 20; 14: a 20-column vertical band
        return r;
    }
    if (level == 13 && !v.room) {
        // LEVELE content mask: the pillars' base row 21; their staging banks and the bonus
        // rooms (row 27 on) lie below.
        r.bounds.y1 = 21 * 16;
        r.proven_extent = false;
    }
    for (const CaveRecord& c : kCaves) {
        // Only locked screens are rooms; a free-follow arrival is an ordinary camera position.
        if (c.level != level || !c.gate || !v.room) continue;
        const i32 room_x = (c.camera & 255) * 16, room_y = (c.camera >> 8) * 16;
        if (v.camera_x == room_x && v.camera_y == room_y) {
            AuthoredRegion cave;
            cave.bounds = {room_x, room_x + kViewWidth, room_y, room_y + kViewHeight};
            cave.id = c.ordinal;
            cave.fixed_screen = true;
            cave.proven_extent = true;
            return cave;
        }
    }
    if (v.room) {
        // An unmapped full follow lock: only the published aperture is established.
        r.bounds = {v.camera_x, v.camera_x + kViewWidth, v.camera_y, v.camera_y + kViewHeight};
        r.id = 81;
        r.fixed_screen = true;
        r.proven_extent = false;
    } else if (v.level_flags & kLevelFlagNoHorizontalFollow) {
        // UpdateCameraScroll mask 02h locks X only.
        r.bounds.x0 = v.camera_x;
        r.bounds.x1 = v.camera_x + kViewWidth;
        r.id = 83;
        r.proven_extent = false;
    } else {
        // ScrollViewRight's conditional 236 fallback: within the header's aperture the header
        // limit bounds the region; a camera published beyond it keeps only its own aperture.
        const i32 sw = std::max<i32>(v.view_width, kViewWidth);
        const i32 header = (v.camera_limit_column + 20) * 16;
        if (v.camera_x + sw <= header && header < r.bounds.x1) r.bounds.x1 = header;
        if (v.camera_x + sw > r.bounds.x1) {
            r.bounds = {v.camera_x, v.camera_x + sw, v.camera_y, v.camera_y + kViewHeight};
            r.id = 82;
            r.proven_extent = false;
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
        out.region.proven_extent = false;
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
