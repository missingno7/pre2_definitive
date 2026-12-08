// Authored world regions for presentation-only widescreen and the follow camera: which world
// rectangle a view may show beyond the simulation's 320x176 window, and where a wider window
// rests. Port of pre2_recon native/level_regions.c (pre2_region_for_view, the presentation
// tables, the cave records, the backing policy) and present_motion.c (pre2_present_window),
// commit 314aa21537ec5cef08722405405d7ef663025fdd. Pure functions of the Scene.
//
// The follow camera (render/follow_camera.hpp) takes the region's bounds as one of its limits and
// is not moved again by present_window; for it the region only decides the black mask. Without
// it, present_window places the presentation window (the simulation's camera, centred) and
// gives the mask.
#pragma once

#include "core/int.hpp"
#include "game/scene.hpp"

namespace pre2::render {

// Half-open world pixels.
struct WorldRect {
    i32 x0 = 0, x1 = 0, y0 = 0, y1 = 0;
};

struct AuthoredRegion {
    WorldRect bounds;
    u16 id = 0;                  // level number, cave ordinal (16..59), or 80..83 (see regions.cpp)
    bool fixed_screen = false;   // a locked room: the original moving 320 aperture, centred
    bool proven_extent = false;  // false: only the published aperture is established
};

// The region the view of `scene` (a Gameplay scene with a World image) belongs to.
AuthoredRegion region_for_view(const Scene& scene);

// The presentation camera (top-left world pixel of a w x h play field) and the part of it that
// may show the world; the rest is literal black. A region narrower than the window is centred,
// otherwise the window rests at its edge; an unsmoothed 320x176 endpoint keeps its original
// aperture even where it panned into void (parity beats reframing). `visible` is clipped to the
// window as the tile raster places it (faithful.hpp raster_camera).
struct PresentWindow {
    double x = 0, y = 0;
    WorldRect visible;
    AuthoredRegion region;
};
PresentWindow present_window(const Scene& scene, double x, double y, int w, int h);

// The level-lifetime backing columns that are world scenery (pre2_region_backing_policy):
// levels 9 and 14 end at column 20 (level 9 keeps its panel graphics in columns 20..49).
int backing_end_column(int level);

}  // namespace pre2::render
