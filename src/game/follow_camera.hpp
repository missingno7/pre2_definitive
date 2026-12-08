// The modern camera's controller (project's own rule, not in the original; view.hpp
// ModernCamera): a dead-zone camera made for this game's movement. With the modern camera on it
// is the simulation's camera: camera.cpp moves CameraCol / CameraRow / FineScroll and the fine X
// offset towards the position this controller asks for, through the original's scroll primitives,
// so activation, culling and every authored limit follow the camera that is shown.
//
// A pure function of the previous controller state and one gameplay tick's facts, in world pixels
// and integers (the simulation has no floating point). The camera position is NOT part of the
// state: every tick reads the simulation's actual camera (after its limits) as its input.
//
// Horizontal: a dead zone of kZoneTenths tenths of the view's width (at least kZoneMin, at most
// kZoneMax). While the player's X is inside it the camera rests; when he crosses an edge the
// camera moves by exactly the excess, so he stays on that edge. The look-ahead (`lead`) shifts the
// zone from the view's centre by up to the zone's width against the direction of the drag, so a
// running player ends at 40 % of the view (up to 640 columns) with 60 % of the picture ahead of
// him. It changes only in a tick in which the player drags the camera on a zone edge: by half the
// drag (the odd pixel carried to the next drag), and the camera moves by the drag plus that
// change, so the player stays on the shifted edge. Nothing moves while he stands or walks inside
// the zone; after a turn he first crosses it, then the lead swings over at half his speed. No
// timers and no recentring.
//
// Vertical, on the body (kBodyAbove pixels above the feet, a fixed offset: not the sprite's cel):
//   * standing or walking (grounded): a small band (kGroundTop..kGroundBottom) so that steps,
//     slopes and platform rides move the picture only once the body leaves it;
//   * jumping and falling: a tall band (kAirTop..kAirBottom). Its top is a full jump (64 pixels,
//     physics-and-collision.md 4) above the ground band's top, so no jump from a resting place
//     moves the picture. Its bottom is the ground band's: a drop below the ground band drags the
//     picture while it happens, so the landing needs no reframing;
//   * a fall deeper than kFallStart below the place the player left the ground: the band's bottom
//     rises towards kFallLine with the depth of the fall, at no more than kFallSpeed pixels a
//     tick on top of the player's own speed (reached and left by kFallRamp a tick), so the
//     picture shows where he is falling to;
//   * flying: a band around the middle (kFlyTop..kFlyBottom), the same room above and below.
// Whenever the body is outside its band the camera closes the gap: by the player's own
// displacement of the tick at once (a ride, a slope and a fall hold him still in the picture; the
// fall line's own rise counts as his displacement), and what is left of the gap in a glide: whole
// pixels a tick, accelerating by kCatchUpRampHalves half pixels up to kCatchUpMax and slowing
// down by kCatchUpBrake to stop on the edge, so a landing on another level of the ground reframes
// in one short, even motion instead of a jump of the picture or a long creep. A dead zone has no
// restoring force, so it cannot oscillate.
//
// The idle look-around (UpdatePlayerStateIdle loc_5D83) asks for `look`: the camera moves
// kLookSpeed a tick in the direction faced until the player is kLookEdge pixels from the opposite
// edge, and back when it ends. It and `held` never change the lead.
//
// Everything is kept inside the bounds the caller gives (the scroll primitives' limits and the
// camera band of levels 5, 8 and 0Dh); an axis the caller locks is left where it is.
#pragma once

#include "core/int.hpp"

namespace pre2::follow {

// ---- tuning (pixels at the original scale; vertical values are body rows of a 176-row field) ----
inline constexpr int kZoneTenths = 2;          // horizontal dead zone: two tenths of the view's width
inline constexpr int kZoneMin = 64, kZoneMax = 128;
inline constexpr int kBodyAbove = 16;          // the body's centre above the feet
inline constexpr int kGroundTop = 88, kGroundBottom = 120;
inline constexpr int kJumpHeight = 64;         // the highest jump
inline constexpr int kAirTop = kGroundTop - kJumpHeight - 4, kAirBottom = kGroundBottom;
inline constexpr int kFallStart = 24;          // fall depth at which the look-ahead begins
inline constexpr int kFallSpan = 96;           // further depth over which the line rises to kFallLine
inline constexpr int kFallLine = 72;           // 88 rows below the feet: 7 ticks of the terminal fall
inline constexpr int kFallSpeed = 4;           // look-ahead speed, pixels a tick
inline constexpr int kFallRamp = 1;            // ... reached and left by this much a tick
inline constexpr int kFlyTop = 72, kFlyBottom = 104;
// The glide's speeds are counted in half pixels a tick (its ramp is one and a half pixels).
inline constexpr int kCatchUpMin = 1, kCatchUpMax = 6;   // glide speed, pixels a tick ...
inline constexpr int kCatchUpRampHalves = 3;   // ... growing by no more than 1.5 pixels per tick
inline constexpr int kCatchUpBrake = 1;        // ... and slowing down by this per tick to stop on the edge
static_assert(kCatchUpBrake > 0 && kFallRamp > 0, "the glides must be able to stop");
inline constexpr int kLookSpeed = 16;          // the idle look-around: pixels a tick
inline constexpr int kLookEdge = 40;           // it stops with the player this far from the view's edge

inline constexpr int kUnbounded = 1 << 28;

// The facts of one gameplay tick the controller reads (camera.cpp fills them from the state).
struct FollowView {
    int view_w = 320, view_h = 176;   // the simulation's play field
    // The player.
    bool subject = false;
    int x = 0, y = 0;                 // record position, Y = the feet
    bool grounded = false, flying = false, held = false;
    int look = 0;                     // the idle look-around asked for: +1 right, -1 left
    // The camera now: the simulation's own (its limits applied), the top-left world pixel.
    int cam_x = 0, cam_y = 0;
    // Where the camera may be (top-left positions, inclusive). A range narrower than nothing
    // (min > max) centres the camera between the two.
    int min_x = -kUnbounded, max_x = kUnbounded, min_y = -kUnbounded, max_y = kUnbounded;
    // An axis the controller does not decide: kept where it is (the original's own routine or no
    // camera motion at all decides it).
    bool lock_x = false, lock_y = false;
    // The tick begins a new framing (level start, respawn, a free cave arrival): no glide.
    bool cut = false;
};

struct FollowState {
    bool valid = false;
    bool has_subject = false;         // subject_x, subject_y hold the player of the previous tick
    int subject_x = 0, subject_y = 0;
    int ground_y = 0;                 // the body's Y where the player last stood (or flew)
    int catch_x = 0, catch_y = 0;     // the glide speeds in force, signed, in half pixels a tick
    int fall_line = kAirBottom;       // the air band's bottom in force during a fall
    int fall_rate = 0;                // how fast it rose in the last tick, pixels a tick
    int look = 0;                     // the look-around offset in force (camera X - the zone's camera X)
    int lead = 0;                     // the zone's centre this far left of the view's centre (-L..L)
    int lead_carry = 0;               // the drag's odd half pixel not yet given to the lead (-1..1)
};

// One tick's result: the next state, the camera wanted (inside the bounds) and, for the
// developer overlay, the zone and the band in force in the picture of that camera.
struct FollowStep {
    FollowState state;
    int x = 0, y = 0;
    int zone_left = 0, zone_right = 0;    // screen columns
    int band_top = 0, band_bottom = 0;    // screen rows of the body
};

// The camera for a tick with nothing before it (or a cut): the player in the middle of the
// horizontal zone and of the ground band, then the bounds.
FollowStep follow_seed(const FollowView& view);

// The camera for `view`, one tick after `previous` (view.cut or an invalid previous state give
// follow_seed).
FollowStep follow_step(const FollowState& previous, const FollowView& view);

// The rows of the bands for a play field of `view_h` rows (the 176-row values moved down by half
// the difference), the horizontal zone of a view `view_w` wide (centred, no lead) and the lead's
// limit (the zone's width).
struct FollowBands {
    int zone_left = 0, zone_right = 0, lead_max = 0;
    int ground_top = 0, ground_bottom = 0, air_top = 0, air_bottom = 0, fly_top = 0, fly_bottom = 0, fall_line = 0;
};
FollowBands follow_bands(int view_w, int view_h);

}  // namespace pre2::follow
