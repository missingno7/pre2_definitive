// The follow camera: where a presentation camera of its own frames the play field (setting
// smooth_camera). A dead-zone camera made for this game's movement; it replaces the simulation's
// tile-stepped camera in the picture only: the simulation, its camera and everything that depends
// on them are untouched (docs/CAMERA.md).
//
// Two separate jobs:
//   * this file decides WHERE the camera is, once per simulation view (one gameplay tick): a pure
//     function of the previous state and the view's facts, in world pixels. It knows nothing
//     about time, refresh rates or rendering;
//   * the presenter shows the camera BETWEEN two views by the same linear interpolation it uses
//     for the sprites (render/presenter.cpp), so a camera that is dragged by the player moves
//     exactly with him and the result does not depend on how often a picture is drawn.
//
// The camera is the top-left world pixel of the presentation's play field (view_w x view_h).
//
// Horizontal: a dead zone centred in the view, 64 pixels wide at 320 (kZoneShare of the width,
// at least kZoneMin and at most kZoneMax). While the player's X is inside it the camera rests;
// when he crosses an edge the camera moves by exactly the excess, so he stays on that edge. There
// is no recentring and nothing to overshoot.
//
// Vertical, on the body (kBodyAbove pixels above the feet, a fixed offset: not the sprite's cel):
//   * standing or walking (grounded): a small band (kGroundTop..kGroundBottom) so that steps,
//     slopes and platform rides move the picture only once the body leaves it;
//   * jumping and falling: a tall band (kAirTop..kAirBottom). Its top is a full jump (64 pixels,
//     physics-and-collision.md 4) above the ground band's top, so no jump from a resting place
//     moves the picture. Its bottom is the ground band's: a drop below the ground band drags the
//     picture while it happens, so the landing needs no reframing (a lower bottom would only
//     turn that drag into a glide after the landing);
//   * a fall deeper than kFallStart below the place the player left the ground: the band's bottom
//     rises towards kFallLine with the depth of the fall, at no more than kFallSpeed pixels a
//     tick on top of the player's own speed (reached and left by kFallRamp a tick, in whole
//     pixels), so the picture shows where he is falling to;
//   * flying: a band around the middle (kFlyTop..kFlyBottom), the same room above and below.
// Whenever the body is outside its band the camera closes the gap: by the player's own
// displacement of the tick at once (a ride, a slope and a fall hold him still in the picture;
// the fall line's own rise counts as his displacement), and what is left of the gap in a glide
// (kCatchUp*): whole pixels a tick, accelerating by kCatchUpRamp up to kCatchUpMax and slowing
// down by kCatchUpBrake to stop on the edge, so a landing on another level of the ground reframes
// in one short, even motion instead of a jump of the picture or a long creep. A camera at rest is
// on a whole pixel.
//
// The landing shake's jolt (PlayerY -3 on alternate ticks) needs no special case: inside a band it
// moves nothing; with the body on the ground band's top edge the first jolt carries the camera
// 3 pixels (it is a move out of the band) and leaves the body inside, so nothing follows; on the
// bottom edge it moves nothing. A dead zone has no restoring force, so it cannot oscillate.
//
// Everything is then kept inside what may be shown: the authored region (render/regions.hpp), the
// simulation's camera band and the part of the world the scene's lists cover.
#pragma once

#include "render/regions.hpp"

namespace pre2::render {

// ---- tuning (pixels at the original scale; vertical values are body rows of a 176-row field) ----
inline constexpr double kZoneShare = 0.2;      // horizontal dead zone: share of the view's width
inline constexpr int kZoneMin = 64, kZoneMax = 128;
inline constexpr int kBodyAbove = 16;          // the body's centre above the feet
inline constexpr int kGroundTop = 88, kGroundBottom = 120;
inline constexpr int kJumpHeight = 64;         // the highest jump
inline constexpr int kAirTop = kGroundTop - kJumpHeight - 4, kAirBottom = kGroundBottom;
inline constexpr int kFallStart = 24;          // fall depth at which the look-ahead begins
inline constexpr int kFallSpan = 96;           // further depth over which the line rises to kFallLine
inline constexpr int kFallLine = 72;           // 88 rows below the feet: 7 ticks of the terminal fall
inline constexpr double kFallSpeed = 4;        // look-ahead speed, pixels a tick
inline constexpr double kFallRamp = 1;         // ... reached and left by this much a tick
inline constexpr int kFlyTop = 72, kFlyBottom = 104;
inline constexpr double kCatchUpMin = 1, kCatchUpMax = 6;   // glide speed, pixels a tick ...
inline constexpr double kCatchUpRamp = 1.5;    // ... growing by no more than this per tick
inline constexpr double kCatchUpBrake = 1;     // ... and slowing down by this per tick to stop on the edge
static_assert(kCatchUpBrake > 0 && kFallRamp > 0, "the glides must be able to stop");
inline constexpr double kLookSpeed = 16;       // the idle look-around: pixels a tick
inline constexpr int kLookEdge = 40;           // it stops with the player this far from the view's edge

// The facts of one simulation view the camera reads (the presenter fills them from the Scene).
struct FollowView {
    int view_w = 320, view_h = 176;   // the presentation's play field
    // The player (Scene: GameplayScene::subject).
    bool subject = false;
    int x = 0, y = 0;                 // record position, Y = the feet
    bool grounded = false, flying = false, held = false;
    int look = 0;
    // The simulation's window (camera, width) in world pixels.
    int sim_x = 0, sim_y = 0, sim_w = 320;
    // What the camera may show.
    WorldRect bounds;                 // the authored region; a region smaller than the view is centred
    int floor_y = 0;                  // the camera band: no row at or below this is shown while bounds allow less
    WorldRect coverage;               // the world the scene's lists are complete for
    // Axes on which the simulation's camera is the camera (centred in the view): a locked room and
    // the X of a level without horizontal follow; the Y of a forced scroll.
    bool sim_axis_x = false, sim_axis_y = false;
    // The view begins a new framing (level start, respawn, cave, another region): no glide from
    // the previous camera.
    bool cut = false;
};

struct FollowState {
    bool valid = false;
    double x = 0, y = 0;              // the camera (limited, look-around included)
    // What the next tick needs.
    double base_x = 0;                // the dead zone's camera X (limited, without the look-around)
    bool has_subject = false;         // subject_x, subject_y hold the player of this view
    int subject_x = 0, subject_y = 0; // the player's position in this view
    int ground_y = 0;                 // the body's Y where the player last stood (or flew)
    double catch_x = 0, catch_y = 0;  // the catch-up speeds in force, signed
    double fall_line = kAirBottom;    // the air band's bottom in force during a fall
    double fall_rate = 0;             // how fast it rose in this view, pixels a tick
    double look = 0;                  // the look-around offset in force (x - base_x)
};

// The camera for a view with nothing before it (or a cut): the player in the middle of the
// horizontal zone and of the ground band, then the limits.
FollowState follow_seed(const FollowView& view);

// The camera for `view`, one tick after `previous` (previous.valid; view.cut or an invalid
// previous state give follow_seed).
FollowState follow_step(const FollowState& previous, const FollowView& view);

// The rows of the bands for a play field of `view_h` rows (the 176-row values moved down by half
// the difference), and the horizontal zone of a view `view_w` wide: for the developer overlay
// and the tests.
struct FollowBands {
    int zone_left = 0, zone_right = 0;
    int ground_top = 0, ground_bottom = 0, air_top = 0, air_bottom = 0, fly_top = 0, fly_bottom = 0, fall_line = 0;
};
FollowBands follow_bands(int view_w, int view_h);

}  // namespace pre2::render
