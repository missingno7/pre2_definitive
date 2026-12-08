// The follow camera (render/follow_camera.hpp) against a small integer model of the player's
// movement: no game data.
//
// The model moves the record position as the game does, in whole pixels a tick: running with an
// acceleration of 1 px/tick up to 5 px/tick and a friction of 3/4 when released; the jump's
// velocity increments per held frame (-65, -51, -35, -20, -10, -5, -2, -1, 0 sixteenths of a
// pixel) with gravity +16 a tick up to 0xC0 (position += velocity >> 4; it reproduces the
// measured peaks of 15, 33, 56 and 64 pixels); falls to the terminal speed; vertical, falling and
// rising platforms; slopes; the hang-glider's climb, glide and dive; the landing shake's jolt
// (PlayerY -3 on alternate ticks).
//
// Checked on every tick of every scenario without limits (the invariants):
//   - no recentring: a player inside his band after the tick (against the previous camera) does
//     not move the camera;
//   - the drag is exact: a player on an edge who moves out of the band moves the camera by
//     exactly his displacement, compared in doubles (the presenter interpolates both with the
//     same alpha, so he stands still in the picture between two views);
//   - no camera move faster than the player's own plus kCatchUpMax (plus kFallSpeed vertically).
// Then the scenarios' own properties (walks, widths, jumps, ledges, falls, rides, slopes, flying,
// the jolt, the limits, cut, held, purity), and a table of measured figures.
//
// Exit 0 = pass, 1 = failure.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "render/follow_camera.hpp"

using namespace pre2::render;

namespace {

int g_checks = 0;
int g_failures = 0;
int g_drags = 0;
std::vector<std::string> g_figures;

std::string fmt(const char* f, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

void check(bool ok, const std::string& what) {
    ++g_checks;
    if (ok) return;
    ++g_failures;
    if (g_failures <= 200) std::printf("FAIL %s\n", what.c_str());
}

void figure(const std::string& line) { g_figures.push_back(line); }

// ---- the movement model -------------------------------------------------------------------------

constexpr int kJumpTable[9] = {-65, -51, -35, -20, -10, -5, -2, -1, 0};
constexpr int kBodyRows = 16;   // kBodyAbove, restated: the test reads rows of the body

// The floor: `left` west of `split`, `right` from it on (feet rows, world Y grows down).
struct Ground {
    int split = 1 << 30;
    int left = 500, right = 500;
    int at(int x) const { return x < split ? left : right; }
};

struct Player {
    int x = 1000, y = 500;
    int vx = 0, vy = 0;
    bool grounded = true, jumping = false;
    int air = 0, hold = 0;

    void jump(int frames) {
        grounded = false;
        jumping = true;
        air = 0;
        hold = frames;
        vy = 0;
    }

    // One tick: `dir` is the horizontal input (-1, 0, +1).
    void tick(int dir, const Ground& g) {
        vx = dir != 0 ? std::clamp(vx + dir, -5, 5) : vx * 3 / 4;
        int nx = x + vx;
        if (g.at(nx) < y) {   // a wall: the floor ahead is above the feet
            nx = x;
            vx = 0;
        }
        x = nx;
        if (grounded) {
            if (g.at(x) <= y) return;
            grounded = false;   // walked off a ledge
            jumping = false;
            air = 1;
            vy = 0;
        }
        if (jumping && air == 0) vy = kJumpTable[0];
        else vy += 16 + (jumping && air > 0 && air < hold && air < 9 ? kJumpTable[air] : 0);
        vy = std::min(vy, 0xC0);
        y += vy >> 4;
        ++air;
        if (vy >= 0 && y >= g.at(x)) {
            y = g.at(x);
            grounded = true;
            jumping = false;
            vy = 0;
        }
    }
};

// ---- a camera run --------------------------------------------------------------------------------

struct Sample {
    FollowView v;
    FollowState s;
};

struct Run {
    FollowView v;
    FollowState s;
    std::vector<Sample> log;

    explicit Run(int view_w = 320, int view_h = 176) {
        v.view_w = view_w;
        v.view_h = view_h;
        v.subject = true;
        v.grounded = true;
    }
    void put(const Player& p) {
        v.x = p.x;
        v.y = p.y;
        v.grounded = p.grounded;
    }
    void seed() {
        s = follow_seed(v);
        log.push_back({v, s});
    }
    void step() {
        s = follow_step(s, v);
        log.push_back({v, s});
        v.cut = false;
    }
    FollowBands bands() const { return follow_bands(v.view_w, v.view_h); }
    int oy() const { return (v.view_h - 176) / 2; }
    double screen_x() const { return v.x - s.x; }
    double row() const { return v.y - kBodyRows - s.y; }   // the body's row in the picture
    // Rest the camera so that the body is at `row` (a valid state: a camera at rest).
    void rest_at_row(double r) {
        s.y = v.y - kBodyRows - r;
        log.back().s = s;
    }
};

bool same(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

bool same(const FollowState& a, const FollowState& b) {
    return a.valid == b.valid && same(a.x, b.x) && same(a.y, b.y) && same(a.base_x, b.base_x) &&
           a.has_subject == b.has_subject && a.subject_x == b.subject_x && a.subject_y == b.subject_y &&
           a.ground_y == b.ground_y && same(a.catch_x, b.catch_x) && same(a.catch_y, b.catch_y) &&
           same(a.fall_line, b.fall_line) && same(a.fall_rate, b.fall_rate) && same(a.look, b.look);
}

// The invariants of a run without limits (see the file's comment).
void invariants(const Run& r, const std::string& name) {
    for (size_t i = 1; i < r.log.size(); ++i) {
        const Sample& a = r.log[i - 1];
        const Sample& b = r.log[i];
        if (b.v.cut || b.v.held || !a.v.subject || !b.v.subject) continue;
        const FollowBands B = follow_bands(b.v.view_w, b.v.view_h);
        const int oy = (b.v.view_h - 176) / 2;
        const double dx = b.v.x - a.v.x, dy = b.v.y - a.v.y;
        const double cdx = b.s.x - a.s.x, cdy = b.s.y - a.s.y;
        const std::string at = fmt("%s tick %zu", name.c_str(), i);

        if (a.s.look == 0 && b.s.look == 0 && b.v.look == 0) {
            const double rel = b.v.x - a.s.x;
            if (rel >= B.zone_left && rel <= B.zone_right) check(cdx == 0, at + ": camera X moved with the player inside the zone");
            const double prel = a.v.x - a.s.x;
            if ((prel == B.zone_right && dx > 0) || (prel == B.zone_left && dx < 0)) {
                ++g_drags;
                check(cdx == dx, at + fmt(": X drag not exact (player %+g, camera %+g)", dx, cdx));
            }
            check(std::abs(cdx) <= std::abs(dx) + kCatchUpMax, at + fmt(": camera X too fast (%+g, player %+g)", cdx, dx));
        }

        double top = 0, bottom = 0, old_bottom = 0;
        bool banded = true;
        if (a.v.grounded && b.v.grounded) {
            top = B.ground_top;
            bottom = old_bottom = B.ground_bottom;
        } else if (a.v.flying && b.v.flying && !a.v.grounded && !b.v.grounded) {
            top = B.fly_top;
            bottom = old_bottom = B.fly_bottom;
        } else if (!a.v.grounded && !b.v.grounded && !a.v.flying && !b.v.flying) {
            top = B.air_top;
            bottom = b.s.fall_line + oy;
            old_bottom = a.s.fall_line + oy;
        } else {
            banded = false;   // the band changed with the player's state
        }
        if (banded) {
            const double rel = (b.v.y - kBodyRows) - a.s.y;
            if (rel >= top && rel <= bottom) check(cdy == 0, at + fmt(": camera Y moved (%+g) with the body inside its band (row %g)", cdy, rel));
            const double prel = (a.v.y - kBodyRows) - a.s.y;
            if ((prel == top && dy < 0) || (prel == old_bottom && bottom == old_bottom && dy > 0)) {
                ++g_drags;
                check(cdy == dy, at + fmt(": Y drag not exact (player %+g, camera %+g)", dy, cdy));
            }
        }
        check(std::abs(cdy) <= std::abs(dy) + kCatchUpMax + kFallSpeed, at + fmt(": camera Y too fast (%+g, player %+g)", cdy, dy));
    }
}

// The glide of camera Y from tick `from` on: its ticks, size and the largest speed beyond the
// player's own motion; whether it is monotonic and whether the camera moved again after it ended.
struct Glide {
    int ticks = 0;
    double size = 0, extra = 0;
    bool monotonic = true;
    bool moved_after = false;
};

Glide glide_y(const Run& r, size_t from) {
    Glide g;
    int sign = 0;
    size_t last = from;
    for (size_t i = from + 1; i < r.log.size(); ++i) {
        const double c = r.log[i].s.y - r.log[i - 1].s.y;
        if (c == 0) continue;
        const int sgn = c > 0 ? 1 : -1;
        if (sign != 0 && sgn != sign) g.monotonic = false;
        sign = sgn;
        g.size += c;
        last = i;
        const double own = r.log[i].v.y - r.log[i - 1].v.y;
        g.extra = std::max(g.extra, std::abs(c) - std::max(0.0, own * sgn));
    }
    g.ticks = static_cast<int>(last - from);
    // The glide ended once the camera stood still for 3 ticks; it must not move after that.
    int still = 0;
    bool ended = false;
    for (size_t i = from + 1; i < r.log.size(); ++i) {
        const double c = r.log[i].s.y - r.log[i - 1].s.y;
        if (c == 0) {
            if (++still >= 3) ended = true;
        } else {
            if (ended) g.moved_after = true;
            still = 0;
        }
    }
    return g;
}

// The camera's Y moves from tick `from` on, as text.
std::string profile_y(const Run& r, size_t from) {
    std::string out;
    for (size_t i = from + 1; i < r.log.size(); ++i) {
        const double c = r.log[i].s.y - r.log[i - 1].s.y;
        if (c != 0) out += fmt("%g ", std::abs(c));
    }
    return out;
}

// ---- the scenarios -------------------------------------------------------------------------------

// Walking from rest in the zone's middle, stopping, turning.
void walk(int view_w, int dir) {
    const std::string name = fmt("walk w%d %s", view_w, dir > 0 ? "right" : "left");
    Run r(view_w);
    Player p;
    Ground flat;
    r.put(p);
    r.seed();
    const FollowBands B = r.bands();
    const double half = (B.zone_right - B.zone_left) / 2.0;
    const double width = B.zone_right - B.zone_left;
    const double edge = dir > 0 ? B.zone_right : B.zone_left, other = dir > 0 ? B.zone_left : B.zone_right;
    const double cam0 = r.s.x;
    const int x0 = p.x;
    check(r.screen_x() == view_w / 2, name + ": the seed is not in the zone's middle");
    int first_move = -1;
    for (int t = 0; t < 60; ++t) {
        p.tick(dir, flat);
        r.put(p);
        r.step();
        const int travel = std::abs(p.x - x0);
        if (travel <= half) check(r.s.x == cam0, name + fmt(": camera moved after %d px", travel));
        else check(r.screen_x() == edge, name + fmt(": screen X %g, not the edge %g after %d px", r.screen_x(), edge, travel));
        if (first_move < 0 && r.s.x != cam0) first_move = travel;
    }
    // Release: the player slows down and stops; the camera stops in the same tick.
    for (int t = 0; t < 12; ++t) {
        const int before = p.x;
        const double cam = r.s.x;
        p.tick(0, flat);
        r.put(p);
        r.step();
        check(r.s.x - cam == p.x - before, name + ": the camera does not move with the slowing player");
        check(r.screen_x() == edge, name + ": screen X left the edge while slowing down");
    }
    // Turn: the camera rests for exactly the zone's width of travel.
    const int turn = p.x;
    const double cam_turn = r.s.x;
    int rest = -1;
    for (int t = 0; t < 60; ++t) {
        p.tick(-dir, flat);
        r.put(p);
        r.step();
        const int travel = std::abs(p.x - turn);
        if (travel <= width) check(r.s.x == cam_turn, name + fmt(": camera moved %d px after the turn", travel));
        else check(r.screen_x() == other, name + ": screen X not on the other edge after the turn");
        if (rest < 0 && r.s.x != cam_turn) rest = travel;
    }
    invariants(r, name);
    figure(fmt("%-28s zone %3.0f px, first camera move after %d px of travel, after the turn after %d px", name.c_str(), width, first_move, rest));
}

void widths() {
    const int expected[][2] = {{320, 64}, {356, 72}, {468, 94}, {640, 128}, {852, 128}};
    for (const auto& e : expected) {
        const FollowBands B = follow_bands(e[0], 176);
        const int w = B.zone_right - B.zone_left;
        check(w == e[1], fmt("zone width at %d: %d, expected %d", e[0], w, e[1]));
        check(B.zone_left == e[0] - B.zone_right, fmt("zone at %d not centred (%d..%d)", e[0], B.zone_left, B.zone_right));
        check(w >= kZoneMin && w <= kZoneMax, fmt("zone width at %d outside the limits", e[0]));
        walk(e[0], 1);
        walk(e[0], -1);
    }
}

// Every jump height (frames held 1..9), standing or running, from every resting row of the
// ground band: the camera's Y never changes.
void jumps() {
    const int peaks_expected[10] = {0, 15, 33, 0, 56, 0, 0, 0, 0, 64};
    int combos = 0, moved = 0;
    for (int view_h : {176, 200}) {
        Run probe(320, view_h);
        const FollowBands B = probe.bands();
        for (int row = B.ground_top; row <= B.ground_bottom; ++row) {
            for (int hold = 1; hold <= 9; ++hold) {
                for (int dir : {0, 1}) {
                    Run r(320, view_h);
                    Player p;
                    Ground flat;
                    r.put(p);
                    r.seed();
                    r.rest_at_row(row);
                    const double cam_y = r.s.y;
                    p.jump(hold);
                    int peak = 0, airborne = 0;
                    for (int t = 0; t < 40; ++t) {
                        p.tick(dir, flat);
                        r.put(p);
                        r.step();
                        peak = std::max(peak, 500 - p.y);
                        if (!p.grounded) ++airborne;
                        if (r.s.y != cam_y) ++moved;
                    }
                    ++combos;
                    invariants(r, fmt("jump h%d row %d hold %d dir %d", view_h, row, hold, dir));
                    if (view_h == 176 && row == 104 && dir == 0) {
                        if (peaks_expected[hold] != 0) check(peak == peaks_expected[hold], fmt("model: jump hold %d peaks at %d, measured %d", hold, peak, peaks_expected[hold]));
                        if (hold == 9) figure(fmt("model: highest jump %d px, %d ticks airborne", peak, airborne + 1));
                    }
                }
            }
        }
    }
    check(moved == 0, fmt("jumps: the camera's Y moved in %d ticks", moved));
    figure(fmt("jumps: %d jumps (rows of the ground band x hold 1..9 x standing/running, heights 176/200), camera Y moved in %d ticks", combos, moved));
}

// Jumping onto a ledge `h` higher, from a resting row.
void ledge_up(int h, int row) {
    const std::string name = fmt("ledge up %d from row %d", h, row);
    Run r;
    Player p;
    Ground g;
    g.split = p.x + 24;
    g.right = 500 - h;
    r.put(p);
    r.seed();
    r.rest_at_row(row);
    p.jump(9);
    size_t landing = 0;
    for (int t = 0; t < 120; ++t) {
        p.tick(t < 30 ? 1 : 0, g);
        r.put(p);
        r.step();
        if (!landing && p.grounded) landing = r.log.size() - 1;
    }
    check(landing != 0 && p.y == 500 - h, name + ": the model did not land on the ledge");
    const FollowBands B = r.bands();
    const double landing_row = (r.log[landing].v.y - kBodyRows) - r.log[landing - 1].s.y;
    // Before the landing the camera does not move (it is a jump).
    for (size_t i = 1; i < landing; ++i) check(r.log[i].s.y == r.log[0].s.y, name + ": camera Y moved during the jump");
    const Glide gl = glide_y(r, landing - 1);
    const double expect_row = std::clamp(landing_row, double(B.ground_top), double(B.ground_bottom));
    check(gl.monotonic, name + ": the glide is not monotonic");
    check(!gl.moved_after, name + ": the camera moved after the glide ended");
    check(r.row() == expect_row, name + fmt(": the body rests at row %g, expected %g (overshoot or trailing)", r.row(), expect_row));
    check(gl.extra <= kCatchUpMax, name + fmt(": glide speed %g beyond the player's motion", gl.extra));
    check(gl.ticks <= 16, name + fmt(": the glide takes %d ticks", gl.ticks));
    invariants(r, name);
    figure(fmt("%-28s landing row %4.0f, glide %3.0f px in %2d ticks: %s", name.c_str(), landing_row, -gl.size, gl.ticks, profile_y(r, landing - 1).c_str()));
}

// Walking off a ledge `h` lower, from a resting row.
void ledge_down(int h, int row) {
    const std::string name = fmt("step down %d from row %d", h, row);
    Run r;
    Player p;
    Ground g;
    g.split = p.x + 20;
    g.right = 500 + h;
    r.put(p);
    r.seed();
    r.rest_at_row(row);
    size_t takeoff = 0, landing = 0;
    for (int t = 0; t < 120; ++t) {
        p.tick(t < 12 ? 1 : 0, g);
        r.put(p);
        r.step();
        if (!takeoff && !p.grounded) takeoff = r.log.size() - 1;
        if (takeoff && !landing && p.grounded) landing = r.log.size() - 1;
    }
    check(landing != 0 && p.y == 500 + h, name + ": the model did not land below");
    const FollowBands B = r.bands();
    const Glide whole = glide_y(r, takeoff - 1);
    const Glide after = glide_y(r, landing);
    check(whole.monotonic, name + ": camera Y not monotonic over the drop");
    check(!after.moved_after, name + ": the camera moved after it settled");
    // The body rests where the drop left it, inside the band (higher than its bottom only by
    // what the fall's look-ahead lifted it), never pulled further.
    const double drop_row = row + h;
    check(r.row() >= B.ground_top && r.row() <= std::min(drop_row, double(B.ground_bottom)), name + fmt(": the body rests at row %g", r.row()));
    if (h <= kFallStart) check(r.row() == std::min(drop_row, double(B.ground_bottom)), name + fmt(": the body rests at row %g", r.row()));
    check(after.size == 0, name + ": reframing after the landing");
    check(after.extra <= kCatchUpMax, name + ": glide too fast");
    invariants(r, name);
    figure(fmt("%-28s camera %3.0f px; after the landing %3.0f px in %2d ticks", name.c_str(), whole.size, after.size, after.ticks));
}

// A fall of `h` pixels, walking off a ledge from the ground band's middle.
void fall(int h, bool shake) {
    const std::string name = fmt("fall %d%s", h, shake ? " + landing shake" : "");
    Run r;
    Player p;
    Ground g;
    g.split = p.x + 20;
    g.right = 500 + h;
    r.put(p);
    r.seed();
    const FollowBands B = r.bands();
    size_t takeoff = 0, landing = 0;
    double max_speed = 0, max_extra = 0, min_line = kAirBottom;
    int engaged_depth = -1;
    std::string lead;
    for (int t = 0; t < 200; ++t) {
        p.tick(t < 12 ? 1 : 0, g);
        r.put(p);
        if (shake && landing && r.log.size() - landing <= 14 && (r.log.size() - landing) % 2 == 1) r.v.y = p.y - 3;
        r.step();
        const Sample& a = r.log[r.log.size() - 2];
        const Sample& b = r.log.back();
        if (!takeoff && !p.grounded) takeoff = r.log.size() - 1;
        if (takeoff && !landing && p.grounded) landing = r.log.size() - 1;
        if (takeoff && !landing) {
            const int depth = (b.v.y - kBodyRows) - b.s.ground_y;
            if (depth <= kFallStart) check(b.s.fall_line == kAirBottom, name + ": look-ahead before kFallStart");
            if (engaged_depth < 0 && b.s.fall_line != kAirBottom) engaged_depth = depth;
            const double cdy = b.s.y - a.s.y, dy = b.v.y - a.v.y;
            check(cdy >= 0, name + ": camera Y not monotonic during the fall");
            const double allow = dy + kFallSpeed + (b.s.catch_y != 0 || a.s.catch_y != 0 ? kCatchUpMax : 0);
            check(cdy <= allow, name + fmt(": camera %g px/tick, player %g", cdy, dy));
            max_speed = std::max(max_speed, cdy);
            max_extra = std::max(max_extra, cdy - dy);
            if (cdy != 0) lead += fmt("%g ", cdy - dy);
            min_line = std::min(min_line, b.s.fall_line);
        }
    }
    check(landing != 0, name + ": the model did not land");
    // The last airborne view: where the fall ended in the picture.
    const Sample& last = r.log[landing - 1];
    const double landing_row = (last.v.y - kBodyRows) - last.s.y;
    const double line_row = last.s.fall_line + r.oy();
    if (h >= 300) check(landing_row == line_row, name + fmt(": body at row %g at the end of the fall, the fall line at %g", landing_row, line_row));
    if (h >= 800) check(min_line == kFallLine, name + ": the fall line did not reach kFallLine");
    const Glide after = glide_y(r, landing - 1);
    check(after.monotonic, name + ": the reframing after the landing is not one glide");
    check(!after.moved_after, name + ": the camera moved after the reframing");
    check(std::abs(after.size) <= std::max(0, kGroundTop - kFallLine) + (shake ? 3 : 0), name + fmt(": reframing of %g px", after.size));
    check(r.row() >= B.ground_top - (shake ? 3 : 0) && r.row() <= B.ground_bottom, name + ": the body does not rest in the ground band");
    if (!shake) invariants(r, name);
    figure(fmt("%-28s look-ahead from depth %3d, line rose %2.0f px, last airborne row %3.0f (line %3.0f), camera <= %4.1f px/tick (+%3.1f), reframing %3.0f px in %2d ticks%s%s",
               name.c_str(), engaged_depth, kAirBottom - min_line, landing_row, line_row, max_speed, max_extra, after.size, after.ticks,
               after.ticks ? ": " : "", after.ticks ? profile_y(r, landing - 1).c_str() : ""));
    figure(fmt("%-28s camera speed beyond the player's, per airborne tick: %s", "", lead.c_str()));
}

// A grounded ride: the body, once on the band's edge, keeps exactly its row.
void ride(const std::string& name, Run& r, const std::vector<int>& steps) {
    const FollowBands B = r.bands();
    int on_edge = 0;
    double edge = -1;
    int last_dir = 0;
    for (int d : steps) {
        const int dir = d > 0 ? 1 : d < 0 ? -1 : 0;
        if (dir != last_dir) edge = -1;   // a new direction starts from inside the band
        last_dir = dir;
        r.v.y += d;
        r.step();
        if (dir == 0) continue;
        const double row = r.row();
        const double target = dir > 0 ? B.ground_bottom : B.ground_top;
        if (edge >= 0) check(row == edge, name + fmt(": the body left the edge (row %g, edge %g)", row, edge));
        else if (row == target) edge = row;
        if (edge >= 0) ++on_edge;
    }
    check(on_edge > 0, name + ": the body never reached the edge");
    invariants(r, name);
}

void rides() {
    for (int speed : {1, 2, 8}) {
        for (int dir : {-1, 1}) {
            Run r;
            r.seed();
            ride(fmt("ride %s %d px/tick", dir < 0 ? "up" : "down", speed), r, std::vector<int>(60, dir * speed));
        }
    }
    // A falling platform: 0.5 px/tick^2 up to 12 px/tick, then back up at 8 px/tick.
    std::vector<int> steps;
    int vel = 0, y = 0, fy = 0;
    for (int t = 0; t < 50; ++t) {
        vel = std::min(vel + 8, 0xC0);
        fy += vel;
        const int ny = fy >> 4;
        steps.push_back(ny - y);
        y = ny;
    }
    for (int t = 0; t < 60; ++t) steps.push_back(-8);
    Run r;
    r.seed();
    ride("falling platform", r, steps);
}

// Slopes: 5 px/tick across, 1..3 px/tick up or down; both coordinates keep their place on the
// edges once there.
void slopes() {
    for (int s = 1; s <= 3; ++s) {
        for (int dir : {-1, 1}) {
            const std::string name = fmt("slope %s %d", dir < 0 ? "up" : "down", s);
            Run r;
            r.seed();
            const FollowBands B = r.bands();
            bool x_on = false, y_on = false;
            for (int t = 0; t < 80; ++t) {
                r.v.x += 5;
                r.v.y += dir * s;
                r.step();
                if (x_on) check(r.screen_x() == B.zone_right, name + ": screen X left the edge");
                x_on = x_on || r.screen_x() == B.zone_right;
                const double edge = dir < 0 ? B.ground_top : B.ground_bottom;
                if (y_on) check(r.row() == edge, name + ": the body left the edge");
                y_on = y_on || r.row() == edge;
            }
            check(x_on && y_on, name + ": the edges were not reached");
            invariants(r, name);
        }
    }
}

void flying() {
    const FollowBands B = follow_bands(320, 176);
    check(B.fly_top == 176 - B.fly_bottom, "fly band: not the same room above and below the body");
    Run r;
    r.v.grounded = false;
    r.v.flying = true;
    r.seed();
    int outside = 0;
    auto run = [&](int ticks, auto&& motion) {
        for (int t = 0; t < ticks; ++t) {
            r.v.x += 5;
            r.v.y += motion();
            r.step();
            if (r.row() < B.fly_top || r.row() > B.fly_bottom) ++outside;
        }
    };
    run(40, [] { return -4; });   // climbing
    int vel = 0;
    run(120, [&] { vel = std::min(vel + 4, 24); return vel >> 4; });   // gliding
    vel = 0;
    run(30, [&] { vel = std::min(vel + 16, 0xC0); return vel >> 4; });   // a dive
    run(30, [] { return -4; });
    check(outside == 0, fmt("flying: the body left the fly band in %d ticks", outside));
    invariants(r, "flying");

    // Taking off from the ground band's bottom edge: a glide into the fly band.
    Run t;
    t.seed();
    t.rest_at_row(B.ground_bottom);
    t.v.grounded = false;
    t.v.flying = true;
    for (int i = 0; i < 40; ++i) t.step();
    const Glide g = glide_y(t, 0);
    check(t.row() == B.fly_bottom && g.monotonic && !g.moved_after, "flying: the take-off reframing");
    figure(fmt("%-28s %3.0f px in %2d ticks", "take-off from row 120", g.size, g.ticks));
}

// The landing shake's jolt (PlayerY -3 on alternate ticks) at rest on a row of the ground band;
// `airborne`: the simulation reports the jolted ticks as not grounded.
void jolt(int row, bool airborne) {
    const std::string name = fmt("jolt row %d%s", row, airborne ? " (airborne on the jolt)" : "");
    Run r;
    r.seed();
    r.rest_at_row(row);
    const int y = r.v.y;
    for (int t = 0; t < 30; ++t) {
        const bool up = t < 14 && t % 2 == 0;
        r.v.y = up ? y - 3 : y;
        r.v.grounded = !(up && airborne);
        r.step();
    }
    const Glide g = glide_y(r, 0);
    int moves = 0;
    for (size_t i = 1; i < r.log.size(); ++i) moves += r.log[i].s.y != r.log[i - 1].s.y;
    const FollowBands B = r.bands();
    if (row > B.ground_top || airborne) {
        check(moves == 0, name + fmt(": the camera moved in %d ticks", moves));
    } else {
        // On the top edge the first jolt carries the camera once (it is a move out of the band);
        // the player is then inside the band and nothing follows: no oscillation.
        check(moves <= 1 && g.monotonic && std::abs(g.size) <= 3, name + fmt(": %d moves, %g px", moves, g.size));
    }
    invariants(r, name);
    figure(fmt("%-40s camera moves %d, total %g px", name.c_str(), moves, g.size));
}

void limits() {
    // Level edges: the camera stops at the bounds, the player walks to the screen's edge and back
    // without moving it until he crosses the far side of the zone.
    {
        Run r;
        Player p;
        p.x = 1300;
        Ground flat;
        r.v.bounds = {0, 1600, 0, 1000};
        r.put(p);
        r.seed();
        const FollowBands B = r.bands();
        for (int t = 0; t < 80; ++t) {
            p.tick(p.x < 1580 ? 1 : 0, flat);
            r.put(p);
            r.step();
            check(r.s.x <= 1600 - 320, "level edge: the camera passed the bounds");
        }
        check(r.s.x == 1280, fmt("level edge: the camera rests at %g", r.s.x));
        int moved_early = 0;
        for (int t = 0; t < 80; ++t) {
            const double cam = r.s.x;
            p.tick(-1, flat);
            r.put(p);
            r.step();
            if (r.s.x != cam && p.x - cam >= B.zone_left) ++moved_early;
            if (r.s.x != cam) check(r.screen_x() == B.zone_left, "level edge: the camera left the bound without dragging");
        }
        check(moved_early == 0, "level edge: the camera moved before the player reached the zone's far edge");
        check(r.s.x < 1280, "level edge: the camera never followed back");
        // The left edge.
        Run l;
        Player q;
        q.x = 300;
        l.v.bounds = {0, 1600, 0, 1000};
        l.put(q);
        l.seed();
        for (int t = 0; t < 80; ++t) {
            q.tick(q.x > 20 ? -1 : 0, flat);
            l.put(q);
            l.step();
            check(l.s.x >= 0, "left edge: the camera passed the bounds");
        }
        check(l.s.x == 0, "left edge: the camera does not rest at 0");
    }
    // A region narrower and lower than the view: centred.
    {
        Run r;
        Player p;
        p.x = 1100;
        p.y = 480;
        Ground flat;
        flat.left = flat.right = 480;
        r.v.bounds = {1000, 1200, 400, 500};
        r.put(p);
        r.seed();
        for (int t = 0; t < 40; ++t) {
            p.tick(t < 10 ? 1 : -1, flat);
            r.put(p);
            r.step();
            check(r.s.x == 1000 - (320 - 200) / 2 && r.s.y == 400 - (176 - 100) / 2, fmt("small region: camera %g,%g not centred", r.s.x, r.s.y));
        }
    }
    // The floor row: no row at or below floor_y, unless the bounds' top forbids it.
    {
        Run r;
        Player p;
        Ground g;
        g.split = p.x + 20;
        g.right = 1400;
        r.v.bounds = {0, 4000, 0, 3000};
        r.v.floor_y = 900;
        r.put(p);
        r.seed();
        for (int t = 0; t < 120; ++t) {
            p.tick(t < 12 ? 1 : 0, g);
            r.put(p);
            r.step();
            check(r.s.y + 176 <= 900, fmt("floor: camera bottom %g below the floor row", r.s.y + 176));
        }
        check(r.s.y == 900 - 176, "floor: the camera does not rest on the floor row");
        Run b;
        b.v.bounds = {0, 4000, 800, 3000};
        b.v.floor_y = 900;
        b.v.y = 1000;
        b.seed();
        check(b.s.y == 800, fmt("floor under the bounds' top: camera %g, expected 800", b.s.y));
    }
    // Coverage: the window stays inside; a coverage narrower than the view gives the simulation's
    // window, centred.
    {
        Run r;
        Player p;
        Ground flat;
        r.v.coverage = {900, 1500, 0, 2000};
        r.put(p);
        r.seed();
        for (int t = 0; t < 100; ++t) {
            p.tick(t < 50 ? 1 : -1, flat);
            r.put(p);
            r.step();
            check(r.s.x >= 900 && r.s.x + 320 <= 1500, "coverage: the window left the coverage");
        }
        Run n(468);
        n.v.coverage = {900, 1300, 0, 2000};
        n.v.sim_x = 950;
        n.v.sim_w = 320;
        n.seed();
        check(n.s.x == 950 - 74, fmt("narrow coverage: camera %g, expected the simulation's window centred", n.s.x));
    }
    // The simulation's axes.
    {
        Run r(468, 200);
        Player p;
        Ground flat;
        r.v.sim_axis_x = true;
        r.v.sim_axis_y = true;
        r.v.sim_x = 777;
        r.v.sim_y = 333;
        r.put(p);
        r.seed();
        for (int t = 0; t < 20; ++t) {
            p.tick(1, flat);
            r.put(p);
            r.v.sim_x += 2;
            r.step();
            check(r.s.x == r.v.sim_x - 74 && r.s.y == 333 - 12, "sim axes: not the simulation's window centred");
        }
        // Released: the player is far outside the zone; one catch-up glide.
        r.v.sim_axis_x = false;
        r.v.sim_axis_y = false;
        const size_t from = r.log.size() - 1;
        for (int t = 0; t < 60; ++t) {
            p.tick(0, flat);
            r.put(p);
            r.step();
        }
        const FollowBands B = r.bands();
        double extra = 0;
        int sign = 0, ticks = 0;
        bool mono = true;
        for (size_t i = from + 1; i < r.log.size(); ++i) {
            const double c = r.log[i].s.x - r.log[i - 1].s.x;
            if (c == 0) continue;
            const int s = c > 0 ? 1 : -1;
            if (sign && s != sign) mono = false;
            sign = s;
            ticks = static_cast<int>(i - from);
            extra = std::max(extra, std::abs(c) - std::abs(double(r.log[i].v.x - r.log[i - 1].v.x)));
        }
        check(mono && r.screen_x() == B.zone_right && extra <= kCatchUpMax, "sim axis released: not one glide to the zone's edge");
        figure(fmt("%-28s gap %4.0f px closed in %2d ticks, peak %g px/tick", "sim X released", r.log[from].v.x - r.log[from].s.x - B.zone_right, ticks, extra));
    }
}

void look_around() {
    Run r;
    r.seed();
    const double base = r.s.x;
    for (int t = 0; t < 20; ++t) {
        r.v.look = 1;
        const double cam = r.s.x;
        r.step();
        check(r.s.x - cam <= kLookSpeed && r.s.x >= cam, "look: not kLookSpeed a tick to the right");
    }
    check(r.screen_x() == kLookEdge, fmt("look: the player at %g, not kLookEdge from the left edge", r.screen_x()));
    for (int t = 0; t < 20; ++t) {
        r.v.look = 0;
        r.step();
    }
    check(r.s.x == base && r.s.look == 0, "look: the offset did not return");
    Run l;
    l.v.bounds = {0, 4000, 0, 3000};
    l.v.x = 3900;
    l.seed();
    for (int t = 0; t < 10; ++t) {
        l.v.look = 1;
        l.step();
    }
    check(l.s.x == 4000 - 320 && l.s.look == 0, "look at the level's edge: the camera passed the bounds");
}

void cut_held_purity() {
    Run r;
    Player p;
    Ground flat;
    r.put(p);
    r.seed();
    for (int t = 0; t < 20; ++t) {
        p.tick(1, flat);
        r.put(p);
        r.step();
    }
    // Cut: the seed of the view.
    FollowView v = r.v;
    v.cut = true;
    v.x += 5000;
    check(same(follow_step(r.s, v), follow_seed(v)), "cut: not the seed");
    FollowState invalid;
    check(same(follow_step(invalid, r.v), follow_seed(r.v)), "invalid previous state: not the seed");
    // Held: the camera does not move while the player is carried off.
    const double cx = r.s.x, cy = r.s.y;
    r.v.held = true;
    for (int t = 0; t < 10; ++t) {
        r.v.x += 30;
        r.v.y -= 20;
        r.step();
        check(r.s.x == cx && r.s.y == cy, "held: the camera moved");
    }
    r.v.held = false;
    r.step();
    check(std::abs(r.s.x - cx) <= kCatchUpMax && std::abs(r.s.y - cy) <= kCatchUpMax, "held released: the camera jumped");
    // No subject: frozen as well.
    r.v.subject = false;
    const FollowState before = r.s;
    r.step();
    check(r.s.x == before.x && r.s.y == before.y, "no subject: the camera moved");
    // Purity: the same inputs give bit-identical states.
    Run a, b;
    Player pa, pb;
    Ground g;
    g.split = pa.x + 20;
    g.right = 800;
    a.put(pa);
    b.put(pb);
    a.seed();
    b.seed();
    for (int t = 0; t < 150; ++t) {
        pa.tick(t < 12 ? 1 : (t > 100 ? -1 : 0), g);
        pb.tick(t < 12 ? 1 : (t > 100 ? -1 : 0), g);
        if (t == 90) {
            pa.jump(5);
            pb.jump(5);
        }
        a.put(pa);
        b.put(pb);
        a.step();
        const FollowState again = follow_step(b.s, b.v);
        b.step();
        check(same(a.s, b.s) && same(again, b.s), fmt("purity: tick %d differs", t));
    }
}

}  // namespace

int main() {
    widths();
    jumps();
    for (int row : {88, 104, 120}) {
        for (int h : {16, 32, 48}) ledge_up(h, row);
    }
    for (int row : {88, 104, 120}) {
        for (int h : {16, 32, 48}) ledge_down(h, row);
    }
    for (int h : {48, 100, 300, 800}) fall(h, false);
    fall(300, true);
    rides();
    slopes();
    flying();
    for (int row : {88, 104, 120}) {
        jolt(row, false);
        jolt(row, true);
    }
    limits();
    look_around();
    cut_held_purity();

    std::printf("figures:\n");
    for (const std::string& f : g_figures) std::printf("  %s\n", f.c_str());
    std::printf("follow camera: %d checks, %d failed (%d exact drags compared)\n", g_checks, g_failures, g_drags);
    return g_failures == 0 ? 0 : 1;
}
