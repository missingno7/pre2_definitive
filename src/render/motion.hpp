// Motion between two published gameplay views: port of pre2_recon native/present_motion.c
// (presenter_interpolate), commit 314aa21537ec5cef08722405405d7ef663025fdd, docs/REUSE.md 1.3.
// The camera is the simulation's published one (the modern camera's included); the presenter
// interpolates it with the same alpha as the sprites (render/presenter.hpp).
#pragma once

#include <vector>

#include "game/scene.hpp"
#include "render/faithful.hpp"

namespace pre2::render {

// A matched identity moving farther than this (Euclidean world pixels) in one view interval is
// a teleport and is not interpolated (presenter.h PRESENTER_TELEPORT_PX).
inline constexpr double kTeleportDistance = 256.0;

// The resolution of alpha: 1/65536 of the interval. Every interpolated position is then an exact
// binary fraction (an integer plus a whole-pixel displacement times alpha), so differences of
// positions with equal displacement (a dragged camera and the player, a platform and its rider)
// are exact and round to the same pixel.
inline constexpr double kAlphaSteps = 65536.0;

// What the picture at a fraction `alpha` of the interval between views A and B shows: the
// discrete content of one endpoint (A at alpha 0, B otherwise: sprite set, cels, tiles, HUD,
// dots), the interpolated simulation camera and the interpolated anchors of moved sprites.
struct Pose {
    const Scene* view = nullptr;
    std::vector<SpritePosition> positions;
    double x = 0, y = 0;        // the simulation's camera (top-left world pixel of its window)
    double alpha = 0;           // quantized to 1 / kAlphaSteps
    bool interpolated = false;  // between A and B (else the endpoint `view` as published)
};

// presenter_interpolate. Sprites match by identity only (id, generation included); screen-space
// sprites and the shake (already in the sprite placements) are never interpolated. An attached
// sprite (SceneSprite::attached, the player's overlay) is placed by the player's pose, not by a
// motion of its own: it takes the player's displacement at this alpha from its place in B (and
// has no position of its own when the player has none). alpha 0 and 1, a camera cut on B and a
// level change give the complete endpoint view with no overrides.
void interpolate(const Scene& a, const Scene& b, double alpha, Pose& out);

// The picture at a fraction `alpha` of the interval between view A, on screen now, and view B, the
// game's next one known ahead of its time (Game::look_ahead). Everything keeps A's discrete content
// (cels, tiles, HUD, what exists) and moves toward its place in B, so a hit, a new object or a
// removal shows at the instant the game gives it, together with its sound. The hero alone (his
// body and overlay) already shows B's cels: what the player just pressed is seen at once. `live`
// is the picture's scene, which `out.view` points to; without a motion to show (alpha 0, a camera
// cut on B, another level) `out.view` is A.
void approach(const Scene& a, const Scene& b, double alpha, Scene& live, Pose& out);

}  // namespace pre2::render
