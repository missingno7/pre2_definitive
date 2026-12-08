// The modern camera's controller (game/follow_camera.hpp) against a small integer model of the
// player's movement: no game data.
//
// The model moves the record position as the game does, in whole pixels a tick: running with an
// acceleration of 1 px/tick up to 5 px/tick and a friction of 3/4 when released; the jump's
// velocity increments per held frame (-65, -51, -35, -20, -10, -5, -2, -1, 0 sixteenths of a
// pixel) with gravity +16 a tick up to 0xC0 (position += velocity >> 4; it reproduces the
// measured peaks of 15, 33, 56 and 64 pixels); falls to the terminal speed; vertical, falling and
// rising platforms; slopes; the hang-glider's climb, glide and dive; the landing shake's jolt
// (PlayerY -3 on alternate ticks). The camera the controller asks for is fed back as the next
// tick's camera (the simulation's scroll primitives reach any position inside the bounds).
//
// Checked on every tick of every scenario without limits (the invariants):
//   - no recentring: a player inside his zone (shifted by the lead) or band after the tick, against
//     the previous camera, does not move the camera;
//   - the drag is exact: a player on an edge who moves out of it moves the camera by exactly his
//     displacement plus the lead's change, and the lead changes by half the drag (the odd pixel
//     carried) within [-L, L];
//   - no camera move faster than the player's own plus the lead's change plus kCatchUpMax (plus
//     kFallSpeed vertically).
// Then the scenarios' own properties (walks with the lead, the lead's carry, widths, jumps, ledges,
// falls, rides, slopes, flying, the jolt, the bounds, the locks, cut, held, purity), and a table
// of measured figures.
//
// Exit 0 = pass, 1 = failure.
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "game/follow_camera.hpp"

using namespace pre2::follow;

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

// The controller's state with the camera it asked for (the next tick's camera).
struct Cam : FollowState {
    int x = 0, y = 0;
};

struct Sample {
    FollowView v;
    Cam s;
};

struct Run {
    FollowView v;
    Cam s;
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
    void take(const FollowStep& o) {
        static_cast<FollowState&>(s) = o.state;
        s.x = o.x;
        s.y = o.y;
    }
    void seed() {
        v.cam_x = s.x;
        v.cam_y = s.y;
        take(follow_seed(v));
        log.push_back({v, s});
    }
    void step() {
        v.cam_x = s.x;
        v.cam_y = s.y;
        take(follow_step(s, v));
        log.push_back({v, s});
        v.cut = false;
    }
    FollowBands bands() const { return follow_bands(v.view_w, v.view_h); }
    int oy() const { return (v.view_h - 176) / 2; }
    int screen_x() const { return v.x - s.x; }
    int row() const { return v.y - kBodyRows - s.y; }   // the body's row in the picture
    // Rest the camera so that the body is at `row` (a valid state: a camera at rest).
    void rest_at_row(int r) {
        s.y = v.y - kBodyRows - r;
        log.back().s = s;
    }
};

bool same(const FollowState& a, const FollowState& b) {
    return a.valid == b.valid && a.has_subject == b.has_subject && a.subject_x == b.subject_x && a.subject_y == b.subject_y &&
           a.ground_y == b.ground_y && a.catch_x == b.catch_x && a.catch_y == b.catch_y && a.fall_line == b.fall_line &&
           a.fall_rate == b.fall_rate && a.look == b.look && a.lead == b.lead && a.lead_carry == b.lead_carry;
}
bool same(const FollowStep& a, const FollowStep& b) {
    return same(a.state, b.state) && a.x == b.x && a.y == b.y && a.zone_left == b.zone_left && a.zone_right == b.zone_right &&
           a.band_top == b.band_top && a.band_bottom == b.band_bottom;
}

// The lead after a drag of `drag` pixels: half the drag with the carry (the model of
// follow_camera.hpp), clamped to [-lmax, lmax] (the carry lost there).
void expect_lead(int lead, int carry, int drag, int lmax, int& out_lead, int& out_carry) {
    if (drag == 0) {
        out_lead = lead;
        out_carry = carry;
        return;
    }
    const int acc = carry + drag;
    const int half = acc / 2;
    out_carry = acc - 2 * half;
    out_lead = lead + half;
    if (out_lead > lmax || out_lead < -lmax) {
        out_lead = std::clamp(out_lead, -lmax, lmax);
        out_carry = 0;
    }
}

// The invariants of a run without limits (see the file's comment).
void invariants(const Run& r, const std::string& name) {
    for (size_t i = 1; i < r.log.size(); ++i) {
        const Sample& a = r.log[i - 1];
        const Sample& b = r.log[i];
        if (b.v.cut || b.v.held || !a.v.subject || !b.v.subject) continue;
        const FollowBands B = follow_bands(b.v.view_w, b.v.view_h);
        const int oy = (b.v.view_h - 176) / 2;
        const int dx = b.v.x - a.v.x, dy = b.v.y - a.v.y;
        const int cdx = b.s.x - a.s.x, cdy = b.s.y - a.s.y;
        const int dlead = b.s.lead - a.s.lead;
        const std::string at = fmt("%s tick %zu", name.c_str(), i);

        check(std::abs(b.s.lead) <= B.lead_max && std::abs(b.s.lead_carry) <= 1, at + fmt(": lead %d (carry %d) out of range", b.s.lead, b.s.lead_carry));
        if (a.s.look == 0 && b.s.look == 0 && b.v.look == 0) {
            const int zl = B.zone_left - a.s.lead, zr = B.zone_right - a.s.lead;
            const int rel = b.v.x - a.s.x;
            if (rel >= zl && rel <= zr) check(cdx == 0 && dlead == 0, at + ": camera X or the lead moved with the player inside the zone");
            const int prel = a.v.x - a.s.x;
            if ((prel == zr && dx > 0) || (prel == zl && dx < 0)) {
                ++g_drags;
                int lead = 0, carry = 0;
                expect_lead(a.s.lead, a.s.lead_carry, dx, B.lead_max, lead, carry);
                check(b.s.lead == lead && b.s.lead_carry == carry, at + fmt(": lead %d carry %d after a drag of %d, expected %d %d", b.s.lead, b.s.lead_carry, dx, lead, carry));
                check(cdx == dx + dlead, at + fmt(": X drag not exact (player %+d, lead %+d, camera %+d)", dx, dlead, cdx));
            }
            check(std::abs(cdx) <= std::abs(dx) + std::abs(dlead) + kCatchUpMax, at + fmt(": camera X too fast (%+d, player %+d)", cdx, dx));
        }

        int top = 0, bottom = 0, old_bottom = 0;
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
            const int rel = (b.v.y - kBodyRows) - a.s.y;
            if (rel >= top && rel <= bottom) check(cdy == 0, at + fmt(": camera Y moved (%+d) with the body inside its band (row %d)", cdy, rel));
            const int prel = (a.v.y - kBodyRows) - a.s.y;
            if ((prel == top && dy < 0) || (prel == old_bottom && bottom == old_bottom && dy > 0)) {
                ++g_drags;
                check(cdy == dy, at + fmt(": Y drag not exact (player %+d, camera %+d)", dy, cdy));
            }
        }
        check(std::abs(cdy) <= std::abs(dy) + kCatchUpMax + kFallSpeed, at + fmt(": camera Y too fast (%+d, player %+d)", cdy, dy));
    }
}

// The glide of camera Y from tick `from` on: its ticks, size and the largest speed beyond the
// player's own motion; whether it is monotonic and whether the camera moved again after it ended.
struct Glide {
    int ticks = 0;
    int size = 0, extra = 0;
    bool monotonic = true;
    bool moved_after = false;
};

Glide glide_y(const Run& r, size_t from) {
    Glide g;
    int sign = 0;
    size_t last = from;
    for (size_t i = from + 1; i < r.log.size(); ++i) {
        const int c = r.log[i].s.y - r.log[i - 1].s.y;
        if (c == 0) continue;
        const int sgn = c > 0 ? 1 : -1;
        if (sign != 0 && sgn != sign) g.monotonic = false;
        sign = sgn;
        g.size += c;
        last = i;
        const int own = r.log[i].v.y - r.log[i - 1].v.y;
        g.extra = std::max(g.extra, std::abs(c) - std::max(0, own * sgn));
    }
    g.ticks = static_cast<int>(last - from);
    // The glide ended once the camera stood still for 3 ticks; it must not move after that.
    int still = 0;
    bool ended = false;
    for (size_t i = from + 1; i < r.log.size(); ++i) {
        const int c = r.log[i].s.y - r.log[i - 1].s.y;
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
        const int c = r.log[i].s.y - r.log[i - 1].s.y;
        if (c != 0) out += fmt("%d ", std::abs(c));
    }
    return out;
}

// ---- the scenarios -------------------------------------------------------------------------------

// Walking from rest in the zone's middle, stopping, turning: the lead grows to the zone's width
// during the drag (the player then on the shifted edge), the camera rests for the zone's width
// after the turn, then the lead swings over.
void walk(int view_w, int dir) {
    const std::string name = fmt("walk w%d %s", view_w, dir > 0 ? "right" : "left");
    Run r(view_w);
    Player p;
    Ground flat;
    r.put(p);
    r.seed();
    const FollowBands B = r.bands();
    const int half = (B.zone_right - B.zone_left) / 2;
    const int width = B.zone_right - B.zone_left;
    const int edge = dir > 0 ? B.zone_right : B.zone_left, other = dir > 0 ? B.zone_left : B.zone_right;
    const int cam0 = r.s.x;
    const int x0 = p.x;
    check(r.screen_x() == view_w / 2 && r.s.lead == 0, name + ": the seed is not in the zone's middle without a lead");
    check(B.lead_max == width, name + ": the lead's limit is not the zone's width");
    int first_move = -1, full_lead = -1;
    for (int t = 0; t < 120; ++t) {
        p.tick(dir, flat);
        r.put(p);
        r.step();
        const int travel = std::abs(p.x - x0);
        if (travel <= half) check(r.s.x == cam0, name + fmt(": camera moved after %d px", travel));
        else check(r.screen_x() == edge - r.s.lead, name + fmt(": screen X %d, not the shifted edge %d after %d px", r.screen_x(), edge - r.s.lead, travel));
        if (first_move < 0 && r.s.x != cam0) first_move = travel;
        if (full_lead < 0 && std::abs(r.s.lead) == B.lead_max) full_lead = travel;
    }
    check(r.s.lead == dir * B.lead_max, name + fmt(": the lead %d did not reach %d", r.s.lead, dir * B.lead_max));
    check(r.screen_x() == other, name + ": a running player with the full lead is not on the zone's far edge position");
    // Release: the player slows down and stops; the camera stops in the same tick (the lead full).
    for (int t = 0; t < 12; ++t) {
        const int before = p.x;
        const int cam = r.s.x;
        p.tick(0, flat);
        r.put(p);
        r.step();
        check(r.s.x - cam == p.x - before, name + ": the camera does not move with the slowing player");
    }
    // Turn: the camera rests for exactly the zone's width of travel, then the lead swings over at
    // half the player's speed.
    const int turn = p.x;
    const int cam_turn = r.s.x;
    int rest = -1, swung = -1;
    for (int t = 0; t < 160; ++t) {
        p.tick(-dir, flat);
        r.put(p);
        r.step();
        const int travel = std::abs(p.x - turn);
        if (travel <= width) check(r.s.x == cam_turn, name + fmt(": camera moved %d px after the turn", travel));
        else check(r.screen_x() == other - r.s.lead, name + ": screen X not on the other shifted edge after the turn");
        if (rest < 0 && r.s.x != cam_turn) rest = travel;
        if (swung < 0 && r.s.lead == -dir * B.lead_max) swung = travel;
    }
    check(r.s.lead == -dir * B.lead_max, name + ": the lead did not swing over");
    invariants(r, name);
    figure(fmt("%-24s zone %3d px, camera moves after %3d px, full lead after %3d px; after the turn moves after %3d px, lead swung after %3d px",
               name.c_str(), width, first_move, full_lead, rest, swung));
}

void widths() {
    const int expected[][2] = {{320, 64}, {356, 72}, {464, 92}, {468, 94}, {640, 128}, {852, 128}};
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

// The lead's own rules: half the drag with the odd pixel carried, clamped to [-L, L]; reset by a
// seed or a cut; untouched by the look-around, by `held` and by a bound.
void lead_rules() {
    // Odd drags: 3 px a tick on the edge gives 1, 2, 1, 2 ... (the carry).
    {
        Run r;
        r.seed();
        const FollowBands B = r.bands();
        r.v.x = r.s.x + B.zone_right;   // on the right edge
        r.step();
        check(r.s.lead == 0, "lead: moved without a drag");
        std::string seq;
        int prev = r.s.lead;
        for (int t = 0; t < 8; ++t) {
            r.v.x += 3;
            r.step();
            seq += fmt("%d ", r.s.lead - prev);
            prev = r.s.lead;
        }
        check(seq == "1 2 1 2 1 2 1 2 ", "lead: odd drags give " + seq);
        check(r.s.lead == 12 && r.screen_x() == B.zone_right - 12, fmt("lead: %d after 24 px of drag", r.s.lead));
        figure("lead per 3 px drag tick: " + seq);
        // A drag back: the zone shifted by the lead, the carry kept with its sign.
        for (int t = 0; t < 200; ++t) {
            r.v.x += 1;
            r.step();
        }
        check(r.s.lead == B.lead_max && r.s.lead_carry == 0, fmt("lead: %d (carry %d) after a long drag, expected %d", r.s.lead, r.s.lead_carry, B.lead_max));
        invariants(r, "lead odd drags");
    }
    // A cut and a seed reset it.
    {
        Run r;
        Player p;
        Ground flat;
        r.put(p);
        r.seed();
        for (int t = 0; t < 60; ++t) {
            p.tick(1, flat);
            r.put(p);
            r.step();
        }
        check(r.s.lead > 0, "lead: no lead after a run");
        r.v.cut = true;
        r.step();
        check(r.s.lead == 0 && r.s.lead_carry == 0 && r.screen_x() == 160, "lead: a cut keeps the lead");
    }
    // Held and the look-around keep it.
    {
        Run r;
        Player p;
        Ground flat;
        r.put(p);
        r.seed();
        for (int t = 0; t < 40; ++t) {
            p.tick(1, flat);
            r.put(p);
            r.step();
        }
        for (int t = 0; t < 10; ++t) {
            p.tick(0, flat);
            r.put(p);
            r.step();
        }
        const int lead = r.s.lead;
        r.v.held = true;
        for (int t = 0; t < 10; ++t) {
            r.v.x += 7;
            r.step();
        }
        check(r.s.lead == lead, "lead: held changed it");
        r.v.held = false;
        r.v.x = r.log[r.log.size() - 11].v.x;
        r.step();
        for (int t = 0; t < 20; ++t) {
            r.v.look = t < 10 ? -1 : 1;
            r.step();
            check(r.s.lead == lead, "lead: the look-around changed it");
        }
        r.v.look = 0;
    }
    // A bound: dragged against it, the lead stays.
    {
        Run r;
        r.v.min_x = 0;
        r.v.max_x = 1000;
        r.v.x = 1100;
        r.seed();
        check(r.s.x == 940 && r.s.lead == 0, fmt("lead at a bound: seed %d", r.s.x));
        int at_bound = -1000;   // the lead when the camera reached the bound
        for (int t = 0; t < 40; ++t) {
            r.v.x += 4;
            r.step();
            check(r.s.x <= 1000, "lead at a bound: the camera passed it");
            if (r.s.x == 1000 && at_bound == -1000) at_bound = r.s.lead;
            else if (r.s.x == 1000) check(r.s.lead == at_bound && r.s.catch_x == 0, fmt("lead at a bound: the lead changed to %d (%d)", r.s.lead, at_bound));
        }
        check(r.s.x == 1000 && at_bound > 0, fmt("lead at a bound: camera %d, lead at the bound %d", r.s.x, at_bound));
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
                    const int cam_y = r.s.y;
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
    const int landing_row = (r.log[landing].v.y - kBodyRows) - r.log[landing - 1].s.y;
    // Before the landing the camera does not move (it is a jump).
    for (size_t i = 1; i < landing; ++i) check(r.log[i].s.y == r.log[0].s.y, name + ": camera Y moved during the jump");
    const Glide gl = glide_y(r, landing - 1);
    const int expect_row = std::clamp(landing_row, B.ground_top, B.ground_bottom);
    check(gl.monotonic, name + ": the glide is not monotonic");
    check(!gl.moved_after, name + ": the camera moved after the glide ended");
    check(r.row() == expect_row, name + fmt(": the body rests at row %d, expected %d (overshoot or trailing)", r.row(), expect_row));
    check(gl.extra <= kCatchUpMax, name + fmt(": glide speed %d beyond the player's motion", gl.extra));
    check(gl.ticks <= 16, name + fmt(": the glide takes %d ticks", gl.ticks));
    invariants(r, name);
    figure(fmt("%-28s landing row %4d, glide %3d px in %2d ticks: %s", name.c_str(), landing_row, -gl.size, gl.ticks, profile_y(r, landing - 1).c_str()));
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
    const int drop_row = row + h;
    check(r.row() >= B.ground_top && r.row() <= std::min(drop_row, B.ground_bottom), name + fmt(": the body rests at row %d", r.row()));
    if (h <= kFallStart) check(r.row() == std::min(drop_row, B.ground_bottom), name + fmt(": the body rests at row %d", r.row()));
    check(after.size == 0, name + ": reframing after the landing");
    check(after.extra <= kCatchUpMax, name + ": glide too fast");
    invariants(r, name);
    figure(fmt("%-28s camera %3d px; after the landing %3d px in %2d ticks", name.c_str(), whole.size, after.size, after.ticks));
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
    int max_speed = 0, max_extra = 0, min_line = kAirBottom;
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
            const int cdy = b.s.y - a.s.y, dy = b.v.y - a.v.y;
            check(cdy >= 0, name + ": camera Y not monotonic during the fall");
            const int allow = dy + kFallSpeed + (b.s.catch_y != 0 || a.s.catch_y != 0 ? kCatchUpMax : 0);
            check(cdy <= allow, name + fmt(": camera %d px/tick, player %d", cdy, dy));
            max_speed = std::max(max_speed, cdy);
            max_extra = std::max(max_extra, cdy - dy);
            if (cdy != 0) lead += fmt("%d ", cdy - dy);
            min_line = std::min(min_line, b.s.fall_line);
        }
    }
    check(landing != 0, name + ": the model did not land");
    // The last airborne view: where the fall ended in the picture.
    const Sample& last = r.log[landing - 1];
    const int landing_row = (last.v.y - kBodyRows) - last.s.y;
    const int line_row = last.s.fall_line + r.oy();
    if (h >= 300) check(landing_row == line_row, name + fmt(": body at row %d at the end of the fall, the fall line at %d", landing_row, line_row));
    if (h >= 800) check(min_line == kFallLine, name + ": the fall line did not reach kFallLine");
    const Glide after = glide_y(r, landing - 1);
    check(after.monotonic, name + ": the reframing after the landing is not one glide");
    check(!after.moved_after, name + ": the camera moved after the reframing");
    check(std::abs(after.size) <= std::max(0, kGroundTop - kFallLine) + (shake ? 3 : 0), name + fmt(": reframing of %d px", after.size));
    check(r.row() >= B.ground_top - (shake ? 3 : 0) && r.row() <= B.ground_bottom, name + ": the body does not rest in the ground band");
    if (!shake) invariants(r, name);
    figure(fmt("%-28s look-ahead from depth %3d, line rose %2d px, last airborne row %3d (line %3d), camera <= %2d px/tick (+%d), reframing %3d px in %2d ticks%s%s",
               name.c_str(), engaged_depth, kAirBottom - min_line, landing_row, line_row, max_speed, max_extra, after.size, after.ticks,
               after.ticks ? ": " : "", after.ticks ? profile_y(r, landing - 1).c_str() : ""));
    figure(fmt("%-28s camera speed beyond the player's, per airborne tick: %s", "", lead.c_str()));
}

// A grounded ride: the body, once on the band's edge, keeps exactly its row.
void ride(const std::string& name, Run& r, const std::vector<int>& steps) {
    const FollowBands B = r.bands();
    int on_edge = 0;
    int edge = -1;
    int last_dir = 0;
    for (int d : steps) {
        const int dir = d > 0 ? 1 : d < 0 ? -1 : 0;
        if (dir != last_dir) edge = -1;   // a new direction starts from inside the band
        last_dir = dir;
        r.v.y += d;
        r.step();
        if (dir == 0) continue;
        const int row = r.row();
        const int target = dir > 0 ? B.ground_bottom : B.ground_top;
        if (edge >= 0) check(row == edge, name + fmt(": the body left the edge (row %d, edge %d)", row, edge));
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
// (shifted) edges once there.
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
                if (x_on) check(r.screen_x() == B.zone_right - r.s.lead, name + ": screen X left the shifted edge");
                x_on = x_on || r.screen_x() == B.zone_right - r.s.lead;
                const int edge = dir < 0 ? B.ground_top : B.ground_bottom;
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
    figure(fmt("%-28s %3d px in %2d ticks", "take-off from row 120", g.size, g.ticks));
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
        check(moves <= 1 && g.monotonic && std::abs(g.size) <= 3, name + fmt(": %d moves, %d px", moves, g.size));
    }
    invariants(r, name);
    figure(fmt("%-40s camera moves %d, total %d px", name.c_str(), moves, g.size));
}

void limits() {
    // Level edges: the camera stops at the bounds, the player walks to the screen's edge and back
    // without moving it until he crosses the far side of the zone.
    {
        Run r;
        Player p;
        p.x = 1300;
        Ground flat;
        r.v.min_x = 0;
        r.v.max_x = 1600 - 320;
        r.put(p);
        r.seed();
        const FollowBands B = r.bands();
        for (int t = 0; t < 80; ++t) {
            p.tick(p.x < 1580 ? 1 : 0, flat);
            r.put(p);
            r.step();
            check(r.s.x <= 1600 - 320, "level edge: the camera passed the bounds");
        }
        check(r.s.x == 1280, fmt("level edge: the camera rests at %d", r.s.x));
        int moved_early = 0;
        for (int t = 0; t < 80; ++t) {
            const int cam = r.s.x;
            p.tick(-1, flat);
            r.put(p);
            r.step();
            if (r.s.x != cam && p.x - cam >= B.zone_left - r.s.lead) ++moved_early;
            if (r.s.x != cam) check(r.screen_x() == B.zone_left - r.s.lead, "level edge: the camera left the bound without dragging");
        }
        check(moved_early == 0, "level edge: the camera moved before the player reached the zone's far edge");
        check(r.s.x < 1280, "level edge: the camera never followed back");
        // The left edge.
        Run l;
        Player q;
        q.x = 300;
        l.v.min_x = 0;
        l.v.max_x = 1600 - 320;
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
    // A range narrower than nothing: centred between the two.
    {
        Run r;
        Player p;
        p.x = 1100;
        p.y = 480;
        Ground flat;
        flat.left = flat.right = 480;
        r.v.min_x = 1000;
        r.v.max_x = 1200 - 320;
        r.v.min_y = 400;
        r.v.max_y = 500 - 176;
        r.put(p);
        r.seed();
        for (int t = 0; t < 40; ++t) {
            p.tick(t < 10 ? 1 : -1, flat);
            r.put(p);
            r.step();
            check(r.s.x == 1000 - (320 - 200) / 2 && r.s.y == 400 - (176 - 100) / 2, fmt("empty range: camera %d,%d not centred", r.s.x, r.s.y));
        }
    }
    // A floor (the camera band): the camera's Y never below max_y.
    {
        Run r;
        Player p;
        Ground g;
        g.split = p.x + 20;
        g.right = 1400;
        r.v.min_y = 0;
        r.v.max_y = 900 - 176;
        r.put(p);
        r.seed();
        for (int t = 0; t < 120; ++t) {
            p.tick(t < 12 ? 1 : 0, g);
            r.put(p);
            r.step();
            check(r.s.y + 176 <= 900, fmt("floor: camera bottom %d below the floor row", r.s.y + 176));
        }
        check(r.s.y == 900 - 176, "floor: the camera does not rest on the floor row");
    }
    // The locks: an axis the caller decides stays where the caller puts it; released, one glide to
    // the zone's edge.
    {
        Run r(464, 176);
        Player p;
        Ground flat;
        r.v.lock_x = true;
        r.v.lock_y = true;
        r.s.x = 777;
        r.s.y = 333;
        r.put(p);
        r.seed();
        check(r.s.x == 777 && r.s.y == 333, "locks: the seed moved a locked axis");
        for (int t = 0; t < 20; ++t) {
            p.tick(1, flat);
            r.put(p);
            r.s.x += 2;   // the original's routine moves it
            r.step();
            check(r.s.x == 777 + 2 * (t + 1) && r.s.y == 333 && r.s.catch_x == 0 && r.s.look == 0, "locks: a locked axis moved");
        }
        r.v.lock_x = false;
        r.v.lock_y = false;
        const size_t from = r.log.size() - 1;
        for (int t = 0; t < 80; ++t) {
            p.tick(0, flat);
            r.put(p);
            r.step();
        }
        const FollowBands B = r.bands();
        int extra = 0, sign = 0, ticks = 0;
        bool mono = true;
        for (size_t i = from + 1; i < r.log.size(); ++i) {
            const int c = r.log[i].s.x - r.log[i - 1].s.x;
            if (c == 0) continue;
            const int s = c > 0 ? 1 : -1;
            if (sign && s != sign) mono = false;
            sign = s;
            ticks = static_cast<int>(i - from);
            extra = std::max(extra, std::abs(c) - std::abs(r.log[i].v.x - r.log[i - 1].v.x));
        }
        check(mono && r.screen_x() == B.zone_right - r.s.lead && extra <= kCatchUpMax, "lock released: not one glide to the zone's edge");
        check(r.s.lead == 0, "lock released: a glide changed the lead");
        figure(fmt("%-28s gap %4d px closed in %2d ticks, peak %d px/tick", "lock X released", r.log[from].v.x - r.log[from].s.x - B.zone_right, ticks, extra));
    }
}

void look_around() {
    Run r;
    r.seed();
    const int base = r.s.x;
    for (int t = 0; t < 20; ++t) {
        r.v.look = 1;
        const int cam = r.s.x;
        r.step();
        check(r.s.x - cam <= kLookSpeed && r.s.x >= cam, "look: not kLookSpeed a tick to the right");
    }
    check(r.screen_x() == kLookEdge, fmt("look: the player at %d, not kLookEdge from the left edge", r.screen_x()));
    for (int t = 0; t < 20; ++t) {
        r.v.look = 0;
        r.step();
    }
    check(r.s.x == base && r.s.look == 0, "look: the offset did not return");
    Run l;
    l.v.min_x = 0;
    l.v.max_x = 4000 - 320;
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
    v.cam_x = r.s.x;
    v.cam_y = r.s.y;
    v.cut = true;
    v.x += 5000;
    check(same(follow_step(r.s, v), follow_seed(v)), "cut: not the seed");
    FollowState invalid;
    FollowView w = r.v;
    w.cam_x = r.s.x;
    w.cam_y = r.s.y;
    check(same(follow_step(invalid, w), follow_seed(w)), "invalid previous state: not the seed");
    // Held: the camera does not move while the player is carried off.
    const int cx = r.s.x, cy = r.s.y;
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
    const Cam before = r.s;
    r.step();
    check(r.s.x == before.x && r.s.y == before.y, "no subject: the camera moved");
    // Purity: the same inputs give identical states.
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
        FollowView bv = b.v;
        bv.cam_x = b.s.x;
        bv.cam_y = b.s.y;
        const FollowStep again = follow_step(b.s, bv);
        b.step();
        check(same(a.s, b.s) && a.s.x == b.s.x && a.s.y == b.s.y && same(again.state, b.s) && again.x == b.s.x, fmt("purity: tick %d differs", t));
    }
}

}  // namespace

int main() {
    widths();
    lead_rules();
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
