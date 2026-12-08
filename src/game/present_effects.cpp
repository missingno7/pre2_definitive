// Present: the point effects drawn into the composed image (recon c/level.c UpdateEffectParticles,
// UpdateFireflies; c/render.c NextWindRandom, UpdateWindAndFlakes). Their motion, the generators
// and the record frees are simulation; each plotted pixel is recorded as a SceneDot of the
// composing image at the moment it is plotted.
#include "game/pools.hpp"
#include "game/present.hpp"
#include "game/present_internal.hpp"
#include "game/tables/level.hpp"
#include "game/tables/math.hpp"

namespace pre2 {

using namespace present_detail;

namespace {

void record_dot(Sim& g, int x, int y, u8 colour, DotKind kind) {
    GameplayScene& gs = composing(g).game;
    SceneDot d;
    d.x = static_cast<i16>(x);
    d.y = static_cast<i16>(y);
    d.or_colour = colour;
    d.kind = kind;
    // The sprites the pass drew so far: the widescreen margin sources DrawSpriteObjects appends
    // after its regular sprites (present_sprites.cpp record_margin_sources) are not part of the
    // original order, and a dot plotted after the pass belongs after the last REGULAR sprite.
    std::size_t before = gs.sprites.size();
    while (before && gs.sprites[before - 1].margin_only) --before;
    d.before_sprite = static_cast<u16>(before);
    push_or_trap(gs.dots, d, "point plot: more dots than Scene capacity");
}

// A world point the routine does not plot because it lies outside the simulation's window (x, y
// relative to the window: 320x176, or the widescreen simulation's width_px x height_px): recorded
// as a margin point (docs/WIDESCREEN.md) when it lies within the window grown by kMarginReach left
// and right and kMarginReachY up and down. Reads the state only for the window and the image.
void record_margin_dot(Sim& g, i32 x, i32 y, u8 colour, DotKind kind) {
    if (g.cfg.margin_sources != GameConfig::MarginSources::All) return;
    const i32 w = g.st.view.geo.width_px, h = g.st.view.geo.height_px;
    if (x >= 0 && x < w && y >= 0 && y < h) return;
    if (x < -kMarginReach || x >= w + kMarginReach || y < -kMarginReachY || y >= h + kMarginReachY) return;
    PresentImage& img = composing(g);
    if (img.game.surface != Surface::World || img.transition.kind == TransitionKind::Iris) return;
    GameplayScene& gs = img.game;
    SceneDot d;
    d.x = static_cast<i16>(x);
    d.y = static_cast<i16>(y);
    d.or_colour = colour;
    d.kind = kind;
    std::size_t before = gs.sprites.size();
    while (before && gs.sprites[before - 1].margin_only) --before;
    d.before_sprite = static_cast<u16>(before);
    d.margin_only = true;
    gs.dots.push_back(d);   // presentation extra: dropped when the list is full
}

}  // namespace

// NextWindRandom (cs:39DF).
u8 next_wind_random(Sim& g) {
    Rng& r = g.st.rng;
    const u16 dx = w16(r.wind_rand_word + r.wind_rand_a);
    r.wind_rand_word = dx;
    const u8 al = b8(r.wind_rand_a + 3 + hi8(dx));
    r.wind_rand_a = al;
    u8 bl = b8(r.wind_rand_b + r.wind_rand_c);
    bl = b8(bl + bl);
    bl = b8(bl + al);
    r.wind_rand_b = bl;
    u8 cl = static_cast<u8>(r.wind_rand_c ^ al);
    cl = static_cast<u8>(cl ^ bl);
    r.wind_rand_c = cl;
    return r.wind_rand_b;
}

// UpdateEffectParticles (cs:4B8E).
void update_effect_particles(Sim& g) {
    GameState& s = g.st;
    // The 20 DebrisRecord entries (c/level.c UpdateEffectParticles: the widescreen simulation's
    // point pool at its current capacity, plotted inside its view's width and height).
    const u16 view_w = s.view.geo.width_px;
    const u16 view_h = s.view.geo.height_px;
    for (unsigned n = 0; n < pool_count(s, PoolKind::Point); ++n) {
        ChainDot& d = point_at(s, n);
        if (d.x == kChainDotFree) continue;
        const u8 ang = d.angle;
        const int tx = tables::kSineTable[ang] >> 2;
        const i16 px = static_cast<i16>(tx * s8(d.distance));
        d.x = w16(d.x + w16(px >> 4));
        const int ty = tables::kCosineTable[ang] >> 2;
        const i16 py = static_cast<i16>(ty * s8(d.distance));
        d.y = w16(d.y + w16(py >> 4));

        u16 ay = w16(neg16(sx8(s.per_life.fine_scroll)) + d.y);
        ay = w16(ay - w16(s.camera.camera_row << 4));
        const u16 ax = w16(d.x - camera_px_x(s));   // the camera's pixel X (modern camera: fine X)
        if (ay < view_h && ax < view_w) record_dot(g, ax, ay, 15, DotKind::Particle);
        else record_margin_dot(g, s16(ax), s16(ay), 15, DotKind::Particle);
        // quirk: every processed record is freed after its plot (level.c UpdateEffectParticles).
        d.x = kChainDotFree;
    }
}

// UpdateFireflies (cs:54AB).
void update_fireflies(Sim& g) {
    GameState& s = g.st;
    for (Firefly& f : s.life.fireflies) {
        if (f.x == kFireflyFree) continue;
        const u8 t = b8(f.timer - 1);
        f.timer = t;
        if (t & 0x80) {
            const u16 seed = step_random_seed(g);
            f.timer = static_cast<u8>((seed & 7) + 3);
            // WanderStepX / WanderStepY: tick scratch (STATE_MAP class T, written before read).
            u8 w0 = static_cast<u8>(next_wind_random(g) & 0x0F);
            if (s16(s.slots.player.x) < (s16(f.x) >> 3)) w0 = neg8(w0);
            if (f.flee & 7) w0 = neg8(w0);
            const u8 wander_x = w0;
            u8 w1 = static_cast<u8>(next_wind_random(g) & 0x0F);
            if (s16(s.slots.player.y) < static_cast<i16>((s16(f.y) >> 3) + 0x20)) w1 = neg8(w1);
            if (f.flee & 7) w1 = neg8(w1);
            const u8 wander_y = w1;
            u8 a = static_cast<u8>(step_random_seed(g) & 0x1F);
            if (s8(wander_x) < 0) a = neg8(a);
            f.vel_x = a;
            u8 spd;
            if (wander_x == 0) {
                spd = 2;
            } else {
                u8 bl = wander_x;
                if (s8(bl) < 0) bl = neg8(bl);
                int ay = s8(wander_y);
                if (ay < 0) ay = -ay;
                ay <<= 3;
                spd = static_cast<u8>(static_cast<unsigned>(ay) / bl);   // |w1| <= 15: a byte quotient
            }
            if (spd >= 0x20) spd = 0x20;
            if (s8(wander_y) < 0) spd = neg8(spd);
            f.vel_y = spd;
            if ((lo8(s.per_life.sprite_pass_counter) & 0x0F) == 0 && (f.flee & 7) != 0) f.flee = b8(f.flee - 1);
        }
        // loc_5573: a signed overflow of the X add keeps the old X.
        const i32 nx = static_cast<i32>(s16(f.x)) + s8(f.vel_x);
        if (nx >= -0x8000 && nx <= 0x7FFF) f.x = w16(nx);
        f.y = w16(f.y + sx8(f.vel_y));
        // XOR plot through the set/reset planes: an odd timer ORs colour 15, an even one 14.
        const u8 colour = (f.timer & 1) ? 15 : 14;
        const u16 ay = w16((s16(f.y) >> 3) - s16(w16(s.camera.camera_row << 4)));
        // c/level.c UpdateFireflies: plotted inside the view's height and width.
        const u16 ax = w16((s16(f.x) >> 3) - s16(camera_px_x(s)));
        if (ay >= s.view.geo.height_px || ax >= s.view.geo.width_px) {
            record_margin_dot(g, s16(ax), s16(ay), colour, DotKind::Firefly);
            continue;
        }
        record_dot(g, ax, ay, colour, DotKind::Firefly);
    }
}

// UpdateWindAndFlakes (cs:3922).
void update_wind_and_flakes(Sim& g) {
    GameState& s = g.st;
    s.life.script_frame_counter = w16(s.life.script_frame_counter + 1);
    if ((lo8(s.per_life.sprite_pass_counter) & 3) == 0) {
        u16 ax = s.life.script_frame_counter;
        const std::size_t bx = s.life.script_pointer.index;
        const auto& w = tables::kWindScripts;
        if (w[bx] != 0xFFFF) {
            if (w[bx] < ax) {
                s.per_life.snow_wind = w16(s.per_life.snow_wind + w[bx + 1]);
                if (w[bx + 3] < ax) s.life.script_pointer.index = w16(s.life.script_pointer.index + 3);
            }
            ax = s.per_life.snow_wind;
            if (s16(ax) < 0) ax = 0;
            if (s16(w[bx + 2]) < s16(ax)) ax = w[bx + 2];
            s.per_life.snow_wind = ax;
        }
    }
    if (s.per_life.snow_wind == 0) return;

    u16 dx = s.per_life.snow_wind;
    // The wind scripts limit SnowWind to FFh; more than 256 flakes would walk past FlakeTable
    // into the fireflies. (c/render.c clamps it to 256 in the widescreen simulation; the scripts
    // never reach it, so the trap stands in both.) The flake field stays the original 320 x 176
    // screen-space field; a wider view tiles it (render/faithful.cpp draw_dots).
    if (dx > kFlakeCount) unreachable_quirk("UpdateWindAndFlakes: SnowWind past FlakeTable");
    const u16 bp = static_cast<u16>(dx >> 1);
    std::size_t i = 0;
    do {
        u16& word = s.life.flake_table[i++];
        word = w16(word + 0x4F);
        const u16 ax = word;
        u8 cl = lo8(ax);
        cl = static_cast<u8>((cl << 1) | (cl >> 7));
        cl &= 3;
        u16 bx = w16(ax - s.camera.camera_col);
        bx &= 0x1FFF;
        if (bx >= 0x1B58) {
            bx = w16(bx - 0x1B58);
            word = bx;               // quirk: the wrapped, camera-relative value is stored back
        }
        const u16 shifted = static_cast<u16>(0x302u << cl);
        const int x0 = (bx % 40) * 8;
        const int y0 = bx / 40;
        const u8 m0 = lo8(shifted);
        for (int b = 0; b < 8; ++b)
            if (m0 & (0x80 >> b)) record_dot(g, x0 + b, y0, 15, DotKind::Flake);
        if (dx > bp) {
            const u8 m1 = hi8(shifted);
            for (int b = 0; b < 8; ++b)
                if (m1 & (0x80 >> b)) record_dot(g, x0 + b, y0 + 1, 15, DotKind::Flake);
        }
        dx = w16(dx - 1);
    } while (dx != 0);
    const u8 r1 = next_wind_random(g);
    const u8 dh = next_wind_random(g);
    const u8 r3 = next_wind_random(g);
    s.life.flake_table[r1] = make16(r3, dh);
}

}  // namespace pre2
