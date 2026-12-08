// The modern camera's controller (follow_camera.hpp; project's own rule): the dead zones, the
// lead, the drag, the glide, the fall look-ahead, the idle look-around and the bounds. Pure: a
// function of the previous state and the tick's facts, integers only, no globals.
#include "game/follow_camera.hpp"

#include <algorithm>
#include <cstdlib>

namespace pre2::follow {

namespace {

constexpr int kFieldRows = 176;   // the simulation's play field: the band rows are given for it

int row_offset(int view_h) { return (view_h - kFieldRows) / 2; }

// Half the horizontal zone: kZoneTenths tenths of the width, rounded half up, so the zone is
// 2 * half wide around view_w / 2 (centred to the pixel in every even view).
int zone_half(int view_w) {
    const int half = (std::max(view_w, 0) * kZoneTenths + 10) / 20;
    return std::clamp(half, kZoneMin / 2, kZoneMax / 2);
}

int floor_div2(int v) { return v >= 0 ? v / 2 : -((1 - v) / 2); }

// The fastest whole-pixel speed, at most `cap`, from which slowing down by `brake` a tick still
// stops within `rest` pixels: r + (r - brake) + (r - 2 brake) + ... <= rest.
int stop_speed(int rest, int brake, int cap) {
    int r = 0;
    while (r + 1 <= cap) {
        int run = 0;
        for (int v = r + 1; v > 0; v -= brake) run += v;
        if (run > rest) break;
        ++r;
    }
    return r;
}

// The glide speed wanted for `rest` pixels of gap that the player's own motion does not close
// (whole pixels): as fast as a constant deceleration allows, so a glide ends by slowing down
// evenly instead of creeping over its last pixels.
int catch_target(int rest) { return std::max(kCatchUpMin, stop_speed(rest, kCatchUpBrake, kCatchUpMax)); }

struct Closing {
    int move = 0;        // signed camera displacement
    int speed = 0;       // signed glide speed in force, half pixels (0: no gap left beyond the own motion)
    bool closed = false; // the gap is closed: the player is exactly on the edge
};

// One axis: `need` is the signed excess of the player beyond his band (0 inside), `motion` his
// displacement of this tick relative to the band's edge (the edge's own motion included),
// `previous` the glide speed in force (half pixels). The camera moves by the part of the motion
// that points out of the band at once, so a player dragged on an edge keeps exactly his place in
// the picture; what is left of the gap is closed at a speed that grows by kCatchUpRampHalves a
// tick up to the speed from which it can still brake onto the edge (catch_target), in whole
// pixels (the half pixel rounded up). It never moves past the edge, so it cannot overshoot.
Closing close_gap(int need, int motion, int previous) {
    if (need == 0) return {};
    const int dir = need > 0 ? 1 : -1;
    const int gap = std::abs(need);
    const int own = std::max(0, motion * dir);
    if (own >= gap) return {need, 0, true};
    const int ramped = previous * dir > 0 ? std::abs(previous) + kCatchUpRampHalves : kCatchUpRampHalves;
    const int speed = std::min(ramped, 2 * catch_target(gap - own));
    const int step = std::min(gap, own + (speed + 1) / 2);
    return {dir * step, dir * speed, step == gap};
}

// A position into [lo, hi], or the middle of the two when the range is empty.
int fit(int c, int lo, int hi) { return lo <= hi ? std::clamp(c, lo, hi) : floor_div2(lo + hi); }

void remember_subject(FollowState& s, const FollowView& v) {
    s.has_subject = v.subject;
    if (v.subject) {
        s.subject_x = v.x;
        s.subject_y = v.y;
    }
}

// The developer overlay's zone (on the zone's own camera, shifted by the lead) and band.
void frame(FollowStep& out, const FollowBands& b, int top, int bottom) {
    out.zone_left = b.zone_left - out.state.lead - out.state.look;
    out.zone_right = b.zone_right - out.state.lead - out.state.look;
    out.band_top = top;
    out.band_bottom = bottom;
}

}  // namespace

FollowBands follow_bands(int view_w, int view_h) {
    const int oy = row_offset(view_h);
    const int half = zone_half(view_w);
    FollowBands b;
    b.zone_left = view_w / 2 - half;
    b.zone_right = view_w / 2 + half;
    b.lead_max = 2 * half;
    b.ground_top = kGroundTop + oy;
    b.ground_bottom = kGroundBottom + oy;
    b.air_top = kAirTop + oy;
    b.air_bottom = kAirBottom + oy;
    b.fly_top = kFlyTop + oy;
    b.fly_bottom = kFlyBottom + oy;
    b.fall_line = kFallLine + oy;
    return b;
}

FollowStep follow_seed(const FollowView& v) {
    const FollowBands b = follow_bands(v.view_w, v.view_h);
    FollowStep out;
    FollowState& s = out.state;
    s.valid = true;
    int x = v.cam_x, y = v.cam_y;
    if (v.subject) {
        const int body = v.y - kBodyAbove;
        x = v.x - v.view_w / 2;
        y = body - (row_offset(v.view_h) + (kGroundTop + kGroundBottom) / 2);
        s.ground_y = body;
    }
    remember_subject(s, v);
    out.x = v.lock_x ? v.cam_x : fit(x, v.min_x, v.max_x);
    out.y = v.lock_y ? v.cam_y : fit(y, v.min_y, v.max_y);
    frame(out, b, b.ground_top, b.ground_bottom);
    return out;
}

FollowStep follow_step(const FollowState& previous, const FollowView& v) {
    if (!previous.valid || v.cut) return follow_seed(v);
    const FollowBands b = follow_bands(v.view_w, v.view_h);
    const int oy = row_offset(v.view_h);
    FollowStep out;
    FollowState& s = out.state;
    s = previous;

    // Held or no player: the camera stays where it is (within the bounds); a frozen camera has no
    // speed, so a later gap starts its glide from rest. The lead is kept.
    if (v.held || !v.subject) {
        s.catch_x = s.catch_y = 0;
        s.fall_rate = 0;
        remember_subject(s, v);
        out.x = v.lock_x ? v.cam_x : fit(v.cam_x, v.min_x, v.max_x);
        out.y = v.lock_y ? v.cam_y : fit(v.cam_y, v.min_y, v.max_y);
        if (!v.lock_x) s.look += out.x - v.cam_x;
        const bool ground = v.grounded || !v.subject;
        frame(out, b, ground ? b.ground_top : v.flying ? b.fly_top : b.air_top,
              ground ? b.ground_bottom : v.flying ? b.fly_bottom : s.fall_line + oy);
        return out;
    }

    const int dx = previous.has_subject ? v.x - previous.subject_x : 0;
    const int dy = previous.has_subject ? v.y - previous.subject_y : 0;

    // ---- horizontal: the dead zone with its lead on the zone's camera, the look-around on top --
    if (v.lock_x) {
        out.x = v.cam_x;
        s.catch_x = 0;
        s.look = 0;
    } else {
        const int base0 = v.cam_x - previous.look;   // the zone's camera (without the look-around)
        const int zl = b.zone_left - previous.lead, zr = b.zone_right - previous.lead;
        const int rel = v.x - base0;
        const int need = rel > zr ? rel - zr : rel < zl ? rel - zl : 0;
        const Closing c = close_gap(need, dx, previous.catch_x);
        // The drag: the part of the move that the player's own displacement makes on the edge.
        int drag = 0;
        if (need != 0) {
            const int dir = need > 0 ? 1 : -1;
            drag = dir * std::min(std::abs(need), std::max(0, dx * dir));
        }
        // The lead grows by half the drag towards the drag's side (the odd half pixel carried),
        // and the camera moves on by that growth: the player stays on the shifted edge.
        int lead = previous.lead, carry = previous.lead_carry;
        if (drag != 0) {
            const int acc = carry + drag;
            const int half = acc / 2;
            carry = acc - 2 * half;
            const int grown = std::clamp(lead + half, -b.lead_max, b.lead_max);
            if (grown != lead + half) carry = 0;
            lead = grown;
        }
        const int base = (c.closed ? v.x - (need > 0 ? zr : zl) : base0 + c.move) + (lead - previous.lead);
        s.catch_x = c.speed;
        const int limited = fit(base, v.min_x, v.max_x);
        if (limited != base) {
            // Held by a bound: the camera is not moving, and the lead does not change either.
            s.catch_x = 0;
            lead = previous.lead;
            carry = previous.lead_carry;
        }
        s.lead = lead;
        s.lead_carry = carry;

        int look = previous.look;
        const int rel_base = v.x - limited;
        if (v.look > 0) {
            look = std::max(look, std::min(look + kLookSpeed, rel_base - kLookEdge));
        } else if (v.look < 0) {
            look = std::min(look, std::max(look - kLookSpeed, rel_base - (v.view_w - kLookEdge)));
        } else {
            look = look > 0 ? std::max(0, look - kLookSpeed) : std::min(0, look + kLookSpeed);
        }
        out.x = fit(limited + look, v.min_x, v.max_x);
        s.look = out.x - limited;
    }

    // ---- vertical: the band of the player's state, on the body ---------------------------------
    const int body = v.y - kBodyAbove;
    int top = 0, bottom = 0;
    int edge_rise = 0;   // how far the band's bottom rose in the picture this tick
    if (v.grounded || v.flying) {
        top = v.grounded ? b.ground_top : b.fly_top;
        bottom = v.grounded ? b.ground_bottom : b.fly_bottom;
        // Standing or flying is where a later fall is measured from.
        s.ground_y = body;
        s.fall_line = kAirBottom;
        s.fall_rate = 0;
    } else {
        int line = previous.fall_line;
        int rate = 0;
        const int depth = body - previous.ground_y;
        if (dy > 0 && depth > kFallStart) {
            // The line's target kAirBottom - (kAirBottom - kFallLine) * share can lie on a half
            // pixel; stop_speed compares whole-pixel runs with the distance to it, for which the
            // distance rounded down is the same bound.
            const int share = std::min(depth - kFallStart, kFallSpan);
            const int rest = line - kAirBottom + (kAirBottom - kFallLine) * share / kFallSpan;
            // Whole pixels a tick, kFallRamp more each tick up to kFallSpeed, slowing down to stop
            // on the target; the line only rises during a fall.
            rate = std::min({previous.fall_rate + kFallRamp, kFallSpeed, stop_speed(rest, kFallRamp, kFallSpeed)});
            rate = std::max(rate, 0);
        }
        line -= rate;
        s.fall_line = line;
        s.fall_rate = rate;
        edge_rise = rate;
        top = b.air_top;
        bottom = line + oy;
    }
    if (v.lock_y) {
        out.y = v.cam_y;
        s.catch_y = 0;
    } else {
        const int rel = body - v.cam_y;
        const int need = rel < top ? rel - top : rel > bottom ? rel - bottom : 0;
        const Closing c = close_gap(need, need > 0 ? dy + edge_rise : dy, previous.catch_y);
        const int y = c.closed ? body - (need > 0 ? bottom : top) : v.cam_y + c.move;
        s.catch_y = c.speed;
        const int limited = fit(y, v.min_y, v.max_y);
        if (limited != y) s.catch_y = 0;
        out.y = limited;
    }

    remember_subject(s, v);
    frame(out, b, top, bottom);
    return out;
}

}  // namespace pre2::follow
