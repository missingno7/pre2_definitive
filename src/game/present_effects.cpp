// Present: the point effects drawn into the composed image: the rope dots, the fireflies and the
// snow, with the wind that drives it (recon c/level.c UpdateEffectParticles, UpdateFireflies;
// c/render.c NextWindRandom, UpdateWindAndFlakes). Their motion, the random generators and the
// freeing of rope dots are simulation; each plotted pixel is recorded as a SceneDot of the
// composing image at the moment it is plotted.
#include <algorithm>
#include <cstdlib>
#include <limits>

#include "game/pools.hpp"
#include "game/present.hpp"
#include "game/present_internal.hpp"
#include "game/tables/level.hpp"
#include "game/tables/math.hpp"

namespace pre2 {

using namespace present_detail;

namespace {

// The snow field: 175 lines of 40 eight-pixel cells, addressed by a cell offset (line * 40 +
// cell). Each flake falls one cell offset of kFlakeFall per frame: two lines down, one cell left.
constexpr int kFlakeFieldCellsPerLine = 40;
constexpr u16 kFlakeFieldCells = 7000;      // 175 lines x 40 cells
constexpr u16 kFlakeOffsetMask = 0x1FFF;
constexpr u16 kFlakeFall = 79;              // 2 * 40 - 1

constexpr u8 kDotColour = 15;
constexpr u8 kFireflyEvenColour = 14;

// Whether a point relative to the simulation's window (320x176, or the widescreen simulation's
// width_px x height_px) lies inside it: the routines plot only those.
bool inside_window(const GameState& s, int x, int y) {
    return x >= 0 && x < s.view.geo.width_px && y >= 0 && y < s.view.geo.height_px;
}

// A dot plotted now is drawn after the regular sprites the pass recorded so far. The widescreen
// margin sprites DrawSpriteObjects appends after its regular ones (present_sprites.cpp
// record_margin_sources) are not part of the original order.
SceneDot make_dot(const GameplayScene& gs, int x, int y, u8 colour, DotKind kind) {
    SceneDot d;
    d.x = static_cast<i16>(x);
    d.y = static_cast<i16>(y);
    d.or_colour = colour;
    d.kind = kind;
    std::size_t regular_sprites = gs.sprites.size();
    while (regular_sprites && gs.sprites[regular_sprites - 1].margin_only) --regular_sprites;
    d.before_sprite = static_cast<u16>(regular_sprites);
    return d;
}

void record_dot(Sim& g, int x, int y, u8 colour, DotKind kind) {
    GameplayScene& gs = composing(g).game;
    push_or_trap(gs.dots, make_dot(gs, x, y, colour, kind), "point plot: more dots than Scene capacity");
}

// A world point the routine does not plot because it lies outside the simulation's window:
// recorded as a margin point (docs/WIDESCREEN.md) when it lies within the window grown by
// kMarginReach left and right and kMarginReachY up and down. Reads the state only for the window
// and the image.
void record_margin_dot(Sim& g, int x, int y, u8 colour, DotKind kind) {
    if (g.cfg.margin_sources != GameConfig::MarginSources::All) return;
    const GameState& s = g.st;
    if (inside_window(s, x, y)) return;
    const int w = s.view.geo.width_px, h = s.view.geo.height_px;
    if (x < -kMarginReach || x >= w + kMarginReach || y < -kMarginReachY || y >= h + kMarginReachY) return;
    PresentImage& img = composing(g);
    if (img.game.surface != Surface::World || img.transition.kind == TransitionKind::Iris) return;
    SceneDot d = make_dot(img.game, x, y, colour, kind);
    d.margin_only = true;
    img.game.dots.push_back(d);   // presentation extra: dropped when the list is full
}

// A point plotted when inside the window, else offered as a margin point.
void plot_or_margin(Sim& g, int x, int y, u8 colour, DotKind kind) {
    if (inside_window(g.st, x, y)) record_dot(g, x, y, colour, kind);
    else record_margin_dot(g, x, y, colour, kind);
}

// A flake: one pixel, or for a large flake three (the pixel and the two below it, the second one
// to the right). `phase` (0..3) places the pixel within its 8-pixel cell, right to left.
void plot_flake(Sim& g, u16 cell_offset, unsigned phase, bool large) {
    const int x = (cell_offset % kFlakeFieldCellsPerLine) * 8 + 6 - static_cast<int>(phase);
    const int y = cell_offset / kFlakeFieldCellsPerLine;
    record_dot(g, x, y, kDotColour, DotKind::Flake);
    if (!large) return;
    record_dot(g, x, y + 1, kDotColour, DotKind::Flake);
    record_dot(g, x + 1, y + 1, kDotColour, DotKind::Flake);
}

}  // namespace

// NextWindRandom: the four-byte mixing generator of the wind, the snow and the fireflies.
// Returns the new WindRandB.
u8 next_wind_random(Sim& g) {
    Rng& r = g.st.rng;
    r.wind_rand_word = static_cast<u16>(r.wind_rand_word + r.wind_rand_a);
    r.wind_rand_a = static_cast<u8>(r.wind_rand_a + 3 + (r.wind_rand_word >> 8));
    r.wind_rand_b = static_cast<u8>(2 * (r.wind_rand_b + r.wind_rand_c) + r.wind_rand_a);
    r.wind_rand_c = static_cast<u8>(r.wind_rand_c ^ r.wind_rand_a ^ r.wind_rand_b);
    return r.wind_rand_b;
}

// UpdateEffectParticles: the rope dots. Each live dot steps along its angle by its distance,
// is plotted where it lands, and is freed: a dot lives for one frame.
void update_effect_particles(Sim& g) {
    GameState& s = g.st;
    // The widescreen simulation's point pool at its current capacity (20 dots in the original).
    for (unsigned n = 0; n < pool_count(s, PoolKind::Point); ++n) {
        ChainDot& d = point_at(s, n);
        if (d.x == kChainDotFree) continue;
        // The table entries are 64 * sin / cos; the step is (entry / 4) * distance / 16 pixels.
        const int distance = static_cast<i8>(d.distance);
        d.x = static_cast<u16>(d.x + (((tables::kSineTable[d.angle] >> 2) * distance) >> 4));
        d.y = static_cast<u16>(d.y + (((tables::kCosineTable[d.angle] >> 2) * distance) >> 4));

        // The fine scroll is read as a signed byte here (it is 0..15 between scroll steps).
        const int fine_scroll = static_cast<i8>(s.per_life.fine_scroll);
        const i16 screen_x = static_cast<i16>(d.x - camera_px_x(s));
        const i16 screen_y = static_cast<i16>(d.y - fine_scroll - s.camera.camera_row * 16);
        plot_or_margin(g, screen_x, screen_y, kDotColour, DotKind::Particle);
        // quirk: every processed dot is freed after its plot (level.c UpdateEffectParticles).
        d.x = kChainDotFree;
    }
}

// UpdateFireflies: the fireflies around the hero. Positions are in 1/8 pixel. When its timer runs
// out a firefly picks a new random velocity towards the hero (away from him while it flees, the
// flee count running down every 16th frame); then it moves and is plotted.
void update_fireflies(Sim& g) {
    GameState& s = g.st;
    for (Firefly& f : s.life.fireflies) {
        if (f.x == kFireflyFree) continue;
        f.timer = static_cast<u8>(f.timer - 1);
        if (static_cast<i8>(f.timer) < 0) {
            f.timer = static_cast<u8>((step_random_seed(g) & 7) + 3);
            const bool fleeing = (f.flee & 7) != 0;
            // The wander steps (WanderStepX / WanderStepY), -15..15: towards the hero's side.
            int wander_x = next_wind_random(g) & 0x0F;
            if (static_cast<i16>(s.slots.player.x) < (static_cast<i16>(f.x) >> 3)) wander_x = -wander_x;
            if (fleeing) wander_x = -wander_x;
            int wander_y = next_wind_random(g) & 0x0F;
            if (static_cast<i16>(s.slots.player.y) < (static_cast<i16>(f.y) >> 3) + 32) wander_y = -wander_y;
            if (fleeing) wander_y = -wander_y;

            int vel_x = step_random_seed(g) & 0x1F;
            if (wander_x < 0) vel_x = -vel_x;
            f.vel_x = static_cast<u8>(vel_x);
            // The vertical speed follows the wander direction's slope, at most 32.
            int vel_y = wander_x == 0 ? 2 : std::min(std::abs(wander_y) * 8 / std::abs(wander_x), 32);
            if (wander_y < 0) vel_y = -vel_y;
            f.vel_y = static_cast<u8>(vel_y);
            if ((s.per_life.sprite_pass_counter & 0x0F) == 0 && fleeing) --f.flee;
        }
        // quirk: a horizontal step that overflows the signed 16-bit X is dropped (the original's
        // overflow branch keeps the old X); the vertical step wraps.
        const int next_x = static_cast<i16>(f.x) + static_cast<i8>(f.vel_x);
        if (next_x >= std::numeric_limits<i16>::min() && next_x <= std::numeric_limits<i16>::max())
            f.x = static_cast<u16>(next_x);
        f.y = static_cast<u16>(f.y + static_cast<i8>(f.vel_y));
        // The plot XORs through the colour planes: an odd timer shows colour 15, an even one 14.
        const u8 colour = (f.timer & 1) ? kDotColour : kFireflyEvenColour;
        const i16 screen_x = static_cast<i16>((static_cast<i16>(f.x) >> 3) - camera_px_x(s));
        const i16 screen_y = static_cast<i16>((static_cast<i16>(f.y) >> 3) - s.camera.camera_row * 16);
        plot_or_margin(g, screen_x, screen_y, colour, DotKind::Firefly);
    }
}

// UpdateWindAndFlakes: the wind script, every 4th frame, then the snow while there is wind.
//
// A level's wind script is a list of entries {start frame, wind step, wind limit} ended by 0xFFFF.
// After the entry's start frame the wind grows by its step; the script moves to the next entry
// once that one's start frame has passed; the wind is kept within 0..limit (signed) while the
// script has an entry. The wind is also the number of flakes.
void update_wind_and_flakes(Sim& g) {
    GameState& s = g.st;
    s.life.script_frame_counter = static_cast<u16>(s.life.script_frame_counter + 1);
    if ((s.per_life.sprite_pass_counter & 3) == 0) {
        const u16 frame = s.life.script_frame_counter;
        const auto& script = tables::kWindScripts;
        const std::size_t entry = s.life.script_pointer.index;
        if (script[entry] != 0xFFFF) {
            if (script[entry] < frame) {
                s.per_life.snow_wind = static_cast<u16>(s.per_life.snow_wind + script[entry + 1]);
                if (script[entry + 3] < frame) s.life.script_pointer.index = static_cast<u16>(entry + 3);
            }
            const i16 limit = static_cast<i16>(script[entry + 2]);
            i16 wind = static_cast<i16>(s.per_life.snow_wind);
            if (wind < 0) wind = 0;
            if (limit < wind) wind = limit;
            s.per_life.snow_wind = static_cast<u16>(wind);
        }
    }
    const unsigned flakes = s.per_life.snow_wind;
    if (flakes == 0) return;
    // The wind scripts limit the wind to FFh; more than 256 flakes would walk past FlakeTable into
    // the fireflies. (c/render.c clamps it to 256 in the widescreen simulation; the scripts never
    // reach it, so the trap stands in both.) The snow field stays the original 320 x 176
    // screen-space field; a wider view tiles it (render/faithful.cpp draw_dots).
    if (flakes > kFlakeCount) unreachable_quirk("UpdateWindAndFlakes: SnowWind past FlakeTable");

    // Each flake falls; the first half (rounded up) are large.
    for (unsigned i = 0; i < flakes; ++i) {
        u16& flake = s.life.flake_table[i];
        flake = static_cast<u16>(flake + kFlakeFall);
        // The pixel phase: bit 7 of the flake word's low byte, and bit 0 as the high bit.
        const unsigned phase = ((flake >> 7) & 1) | ((flake & 1) << 1);
        // The flake moves with the camera: one cell per camera column.
        u16 cell_offset = static_cast<u16>((flake - s.camera.camera_col) & kFlakeOffsetMask);
        if (cell_offset >= kFlakeFieldCells) {
            cell_offset = static_cast<u16>(cell_offset - kFlakeFieldCells);
            flake = cell_offset;   // quirk: the wrapped, camera-relative value is stored back
        }
        plot_flake(g, cell_offset, phase, flakes - i > flakes / 2);
    }
    // One random flake gets a new random place.
    const u8 renewed = next_wind_random(g);
    const u8 high = next_wind_random(g);
    const u8 low = next_wind_random(g);
    s.life.flake_table[renewed] = static_cast<u16>(high << 8 | low);
}

}  // namespace pre2
