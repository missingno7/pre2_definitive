// The follow camera (follow_camera.hpp): the dead zones, the drag, the catch-up glide, the fall
// look-ahead, the idle look-around and the limits. Pure: a function of the previous state and the
// view, no time, no globals.
#include "render/follow_camera.hpp"

#include <algorithm>
#include <cmath>

namespace pre2::render {

namespace {

constexpr int kFieldRows = 176;   // the simulation's play field: the band rows are given for it

int row_offset(int view_h) { return (view_h - kFieldRows) / 2; }

// Half the horizontal zone: the zone is 2 * half wide around view_w / 2, so it is centred to the
// pixel in every even view (a width of the other parity than the view would leave it half a pixel
// off).
int zone_half(int view_w) {
    const int half = static_cast<int>(std::lround(view_w * kZoneShare / 2));
    return std::clamp(half, kZoneMin / 2, kZoneMax / 2);
}

// The fastest whole-pixel speed, at most `cap`, from which slowing down by `brake` a tick still
// stops within `rest` pixels: r + (r - brake) + (r - 2 brake) + ... <= rest.
double stop_speed(double rest, double brake, double cap) {
    double r = 0;
    while (r + 1 <= cap) {
        double run = 0;
        for (double v = r + 1; v > 0; v -= brake) run += v;
        if (run > rest) break;
        r += 1;
    }
    return r;
}

// The catch-up speed wanted for `rest` pixels of gap that the player's own motion does not close:
// as fast as a constant deceleration allows, so a glide ends by slowing down evenly instead of
// creeping over its last pixels.
double catch_target(double rest) { return std::max(kCatchUpMin, stop_speed(rest, kCatchUpBrake, kCatchUpMax)); }

struct Closing {
    double move = 0;     // signed camera displacement
    double speed = 0;    // signed catch-up speed in force (0: no gap left beyond the own motion)
    bool closed = false; // the gap is closed: the subject is exactly on the edge
};

// One axis: `need` is the signed excess of the subject beyond its band (0 inside), `motion` the
// subject's displacement of this tick relative to the band's edge (the edge's own motion
// included), `previous` the catch-up speed in force. The camera moves by the part of the motion
// that points out of the band at once, so a subject dragged on an edge keeps exactly its place in
// the picture; what is left of the gap is closed at a speed that grows by kCatchUpRamp a tick up
// to the speed from which it can still brake onto the edge (catch_target), in whole pixels (a
// camera at rest stays on a whole pixel). It never moves past the edge, so it cannot overshoot.
Closing close_gap(double need, double motion, double previous) {
    if (need == 0) return {};
    const double dir = need > 0 ? 1 : -1;
    const double gap = std::abs(need);
    const double own = std::max(0.0, motion * dir);
    if (own >= gap) return {need, 0, true};
    const double ramped = previous * dir > 0 ? std::abs(previous) + kCatchUpRamp : kCatchUpRamp;
    const double speed = std::min(ramped, catch_target(gap - own));
    const double step = std::min(gap, own + std::round(speed));
    return {dir * step, dir * speed, step == gap};
}

// ---- the limits --------------------------------------------------------------------------------

// A window of `size` into [lo, hi): clamped into it, or the region centred when it is smaller.
double fit(double c, int lo, int hi, int size) {
    if (hi - lo >= size) return std::clamp(c, static_cast<double>(lo), static_cast<double>(hi - size));
    return lo - (size - (hi - lo)) / 2;
}

double sim_centred_x(const FollowView& v) { return v.sim_x - (v.view_w - v.sim_w) / 2; }
double sim_centred_y(const FollowView& v) { return v.sim_y - row_offset(v.view_h); }

// An empty rectangle (the default) does not limit.
bool spans_x(const WorldRect& r) { return r.x1 > r.x0; }
bool spans_y(const WorldRect& r) { return r.y1 > r.y0; }

double limit_x(double x, const FollowView& v) {
    if (v.sim_axis_x) return sim_centred_x(v);
    if (spans_x(v.bounds)) x = fit(x, v.bounds.x0, v.bounds.x1, v.view_w);
    if (spans_x(v.coverage)) {
        if (v.coverage.x1 - v.coverage.x0 < v.view_w) return sim_centred_x(v);
        x = std::clamp(x, static_cast<double>(v.coverage.x0), static_cast<double>(v.coverage.x1 - v.view_w));
    }
    return x;
}

double limit_y(double y, const FollowView& v) {
    if (v.sim_axis_y) return sim_centred_y(v);
    if (spans_y(v.bounds)) y = fit(y, v.bounds.y0, v.bounds.y1, v.view_h);
    if (v.floor_y > 0) {
        double lowest = v.floor_y - v.view_h;
        if (spans_y(v.bounds)) lowest = std::max(lowest, static_cast<double>(v.bounds.y0));
        y = std::min(y, lowest);
    }
    if (spans_y(v.coverage)) {
        if (v.coverage.y1 - v.coverage.y0 < v.view_h) return sim_centred_y(v);
        y = std::clamp(y, static_cast<double>(v.coverage.y0), static_cast<double>(v.coverage.y1 - v.view_h));
    }
    return y;
}

// The shown X: the base plus the look-around offset, limited; the offset kept is the one in effect.
void show_x(FollowState& s, const FollowView& v) {
    s.x = limit_x(s.base_x + s.look, v);
    s.look = s.x - s.base_x;
}

void remember_subject(FollowState& s, const FollowView& v) {
    s.has_subject = v.subject;
    if (v.subject) {
        s.subject_x = v.x;
        s.subject_y = v.y;
    }
}

}  // namespace

FollowBands follow_bands(int view_w, int view_h) {
    const int oy = row_offset(view_h);
    const int half = zone_half(view_w);
    FollowBands b;
    b.zone_left = view_w / 2 - half;
    b.zone_right = view_w / 2 + half;
    b.ground_top = kGroundTop + oy;
    b.ground_bottom = kGroundBottom + oy;
    b.air_top = kAirTop + oy;
    b.air_bottom = kAirBottom + oy;
    b.fly_top = kFlyTop + oy;
    b.fly_bottom = kFlyBottom + oy;
    b.fall_line = kFallLine + oy;
    return b;
}

FollowState follow_seed(const FollowView& v) {
    FollowState s;
    s.valid = true;
    if (v.subject) {
        const int body = v.y - kBodyAbove;
        s.base_x = v.x - v.view_w / 2;
        s.y = body - (row_offset(v.view_h) + (kGroundTop + kGroundBottom) / 2);
        s.ground_y = body;
    } else {
        s.base_x = sim_centred_x(v);
        s.y = sim_centred_y(v);
    }
    remember_subject(s, v);
    s.base_x = limit_x(s.base_x, v);
    s.y = limit_y(s.y, v);
    show_x(s, v);
    return s;
}

FollowState follow_step(const FollowState& previous, const FollowView& v) {
    if (!previous.valid || v.cut) return follow_seed(v);
    FollowState s = previous;

    // Held or no player: the camera stays where it is (within the limits); a frozen camera has no
    // speed, so a later gap starts its glide from rest.
    if (v.held || !v.subject) {
        s.catch_x = s.catch_y = 0;
        s.fall_rate = 0;
        remember_subject(s, v);
        s.base_x = limit_x(s.base_x, v);
        s.y = limit_y(s.y, v);
        show_x(s, v);
        return s;
    }

    const FollowBands b = follow_bands(v.view_w, v.view_h);
    const int oy = row_offset(v.view_h);
    const double dx = previous.has_subject ? v.x - previous.subject_x : 0;
    const double dy = previous.has_subject ? v.y - previous.subject_y : 0;

    // ---- horizontal: the dead zone on the base camera, then the look-around on top -------------
    {
        const double rel = v.x - previous.base_x;
        const double need = rel > b.zone_right ? rel - b.zone_right : rel < b.zone_left ? rel - b.zone_left : 0;
        const Closing c = close_gap(need, dx, previous.catch_x);
        const double base = c.closed ? v.x - (need > 0 ? b.zone_right : b.zone_left) : previous.base_x + c.move;
        s.catch_x = c.speed;
        const double limited = limit_x(base, v);
        if (limited != base) s.catch_x = 0;   // held by a limit: the camera is not moving
        s.base_x = limited;

        double look = previous.look;
        const double rel_base = v.x - s.base_x;
        if (v.look > 0) {
            look = std::max(look, std::min(look + kLookSpeed, rel_base - kLookEdge));
        } else if (v.look < 0) {
            look = std::min(look, std::max(look - kLookSpeed, rel_base - (v.view_w - kLookEdge)));
        } else {
            look = look > 0 ? std::max(0.0, look - kLookSpeed) : std::min(0.0, look + kLookSpeed);
        }
        s.look = look;
        show_x(s, v);
    }

    // ---- vertical: the band of the player's state, on the body ---------------------------------
    {
        const int body = v.y - kBodyAbove;
        int top = 0;
        double bottom = 0;
        double edge_rise = 0;   // how far the band's bottom rose in the picture this tick
        if (v.grounded || v.flying) {
            top = v.grounded ? b.ground_top : b.fly_top;
            bottom = v.grounded ? b.ground_bottom : b.fly_bottom;
            // Standing or flying is where a later fall is measured from.
            s.ground_y = body;
            s.fall_line = kAirBottom;
            s.fall_rate = 0;
        } else {
            double line = previous.fall_line;
            double rate = 0;
            const int depth = body - previous.ground_y;
            if (dy > 0 && depth > kFallStart) {
                const double share = std::min(depth - kFallStart, kFallSpan) / static_cast<double>(kFallSpan);
                const double target = kAirBottom - (kAirBottom - kFallLine) * share;
                // Whole pixels a tick, kFallRamp more each tick up to kFallSpeed, slowing down to
                // stop on the target; the line only rises during a fall.
                rate = std::min({previous.fall_rate + kFallRamp, kFallSpeed, stop_speed(line - target, kFallRamp, kFallSpeed)});
                rate = std::max(rate, 0.0);
            }
            line -= rate;
            s.fall_line = line;
            s.fall_rate = rate;
            edge_rise = rate;
            top = b.air_top;
            bottom = line + oy;
        }
        const double rel = body - previous.y;
        const double need = rel < top ? rel - top : rel > bottom ? rel - bottom : 0;
        const Closing c = close_gap(need, need > 0 ? dy + edge_rise : dy, previous.catch_y);
        const double y = c.closed ? body - (need > 0 ? bottom : static_cast<double>(top)) : previous.y + c.move;
        s.catch_y = c.speed;
        const double limited = limit_y(y, v);
        if (limited != y) s.catch_y = 0;
        s.y = limited;
    }

    remember_subject(s, v);
    return s;
}

}  // namespace pre2::render
