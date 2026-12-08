// Motion between two published gameplay views and the smooth camera: port of pre2_recon
// native/present_motion.c (presenter_interpolate, presenter_camera), commit
// 314aa21537ec5cef08722405405d7ef663025fdd. docs/REUSE.md 1.3 and 1.4.
#pragma once

#include <vector>

#include "core/logical_time.hpp"
#include "game/scene.hpp"
#include "render/faithful.hpp"

namespace pre2::render {

// A matched identity moving farther than this (Euclidean world pixels) in one view interval is
// a teleport and is not interpolated (presenter.h PRESENTER_TELEPORT_PX).
inline constexpr double kTeleportDistance = 256.0;

// What the picture at a fraction `alpha` of the interval between views A and B shows: the
// discrete content of one endpoint (A at alpha 0, B otherwise: sprite set, cels, tiles, HUD,
// dots), the interpolated simulation camera and the interpolated anchors of moved sprites.
struct Pose {
    const Scene* view = nullptr;
    std::vector<SpritePosition> positions;
    double x = 0, y = 0;   // camera (top-left world pixel of the 320 window)
    double alpha = 0;
};

// presenter_interpolate. Sprites match by identity only (id, generation included); screen-space
// sprites and the shake (already in the sprite placements) are never interpolated. alpha 0 and 1,
// a camera cut on B and a level change give the complete endpoint view with no overrides.
void interpolate(const Scene& a, const Scene& b, double alpha, Pose& out);

// State of the smooth camera (presenter_camera's PresenterCamera).
struct CameraFollow {
    double x = 0, y = 0;
    LogicalTime time{};
    u32 epoch = 0, cut_frame = 0, player_id = 0;
    int seeded = 0;   // 0: unseeded; otherwise the region id + 1 it was seeded in
};

// presenter_camera: a first-order follow of the player (render slot 1) at logical time `t` for a
// play field `w` wide: k = 1 - exp(-dt / tau). Reseeds on a region change, time going
// backwards, a level change, a new player identity or a new camera cut; fixed rooms and a view
// without the player use the simulation camera; forced vertical scroll (level flag 4) follows
// the interpolated simulation Y. Repeating a time does not move it. Returns the clamped camera.
void follow_camera(CameraFollow& state, const Pose& pose, LogicalTime t, int w, double tau, double& x, double& y);

}  // namespace pre2::render
