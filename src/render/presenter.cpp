#include "render/presenter.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

#include "render/regions.hpp"
#include "render/scene_compare.hpp"
#include "render/screens.hpp"

namespace pre2::render {

namespace {

constexpr u32 kBlack = 0xFF000000u;
static_assert(kMaxPresentWidth <= kMaxSceneWidth, "margin sources are recorded for presentations up to kMaxSceneWidth");

// presenter.c fraction: the position of t in [a, b], 0 when the interval is empty.
double fraction(LogicalTime t, LogicalTime a, LogicalTime b) {
    if (t <= a || b <= a) return 0;
    if (t >= b) return 1;
    return (t - a).seconds() / (b - a).seconds();
}

u32 rgb(assets::Rgb6 c) { return kBlack | static_cast<u32>(expand6(c.r)) << 16 | static_cast<u32>(expand6(c.g)) << 8 | expand6(c.b); }

// presenter.c rgb: expanded components lerped and rounded.
u32 rgb_lerp(assets::Rgb6 a, assets::Rgb6 b, double t) {
    const auto mix = [t](u8 x, u8 y) {
        const double ex = expand6(x), ey = expand6(y);
        return static_cast<u32>(std::floor(ex + (ey - ex) * t + 0.5));
    };
    return kBlack | mix(a.r, b.r) << 16 | mix(a.g, b.g) << 8 | mix(a.b, b.b);
}

// Palette fades (setting smooth_fades). Two consecutive published pictures are blended when the
// later one says its palette continues a fade (Scene::palette_change) and nothing else about the
// pair makes the colours incomparable: same kind of scene, same level, the video output on in
// both (the blank gate is a cut), and an actual difference. Every changing entry then moves
// linearly over the logical interval between the two publications; entries that do not change
// stay put. Whether the indexed image changes at the same step does not matter: the colours of
// the picture on screen move continuously and the image itself stays what the original shows
// until its own step (and is interpolated by the other enhancements when they are on).
bool fade_pair(const Scene& a, const Scene* b) {
    return b && b->palette_change == PaletteChange::Fade && a.kind == b->kind && a.level_epoch == b->level_epoch && !a.blank && !b->blank &&
           a.palette != b->palette;
}

// Where t lies in a fade between publications at a and b: the blend is complete at b, and it
// lasts at most one presentation delay, because the destination of a longer interval only becomes
// known that long before its own instant (the picture is never shown ahead of what is published).
// Intervals up to one delay (every fade step of the game: a retrace, a gameplay frame) blend over
// their whole length.
double fade_fraction(LogicalTime t, LogicalTime a, LogicalTime b) {
    const LogicalTime start = b - a > kPresentationDelay ? b - kPresentationDelay : a;
    return fraction(t, start, b);
}

// The 0xFFRRGGBB of every palette entry at fraction t of a fade pair (rounded once, from the
// exact colours of both endpoints); t = 0 gives the faithful colours.
std::array<u32, 256> fade_lut(const Scene& a, const Scene* b, double t) {
    std::array<u32, 256> lut{};
    for (std::size_t i = 0; i < 256; ++i) lut[i] = b ? rgb_lerp(a.palette[i], b->palette[i], t) : rgb(a.palette[i]);
    return lut;
}

// Whether the picture of record j continues the colours of record j - 1 as one fade: the same kind
// of scene and level, the video output on in both, and the palette either unchanged or moved by a
// fade (anything else is a cut).
bool continues(const Scene& a, const Scene& b) {
    return a.kind == b.kind && a.level_epoch == b.level_epoch && !a.blank && !b.blank &&
           (a.palette == b.palette || b.palette_change == PaletteChange::Fade);
}

// The 0xFFRRGGBB of every palette entry at time t for a picture that carries a look-ahead
// (Scene::palette_ahead, a retrace-paced fade): an entry that will change again moves linearly
// from the instant of its last change (the colour it has then is exact) to the instant of its
// next change (exact as well), so it keeps moving over the retraces in which it does not step.
// The last change is found in the history (or the first record of the fade, or of the run of
// continuing pictures, when there is none); entries that do not change again stay put.
std::array<u32, 256> ramp_lut(const Scene& f, LogicalTime t, const std::array<LogicalTime, 256>& since) {
    const PaletteAhead& a = *f.palette_ahead;
    std::array<u32, 256> lut{};
    for (std::size_t e = 0; e < 256; ++e) {
        lut[e] = rgb(f.palette[e]);
        if (a.retraces[e] == 0) continue;
        LogicalTime to = a.first_at;
        for (u16 n = 1; n < a.retraces[e]; ++n) to = to + kRetrace;
        const LogicalTime from = since[e];
        if (to > from) lut[e] = rgb_lerp(f.palette[e], a.next[e], fraction(t, from, to));
    }
    return lut;
}

// presenter.c same_transition: consecutive steps of one transition that may be blended.
bool same_transition(const Scene& a, const Scene* b) {
    if (!b) return false;
    const Transition& s = a.transition;
    const Transition& t = b->transition;
    if (a.kind != b->kind || a.blank != b->blank || s.kind == TransitionKind::None || s.kind != t.kind || s.phase != t.phase ||
        s.steps != t.steps || t.step < s.step || a.level_epoch != b->level_epoch)
        return false;
    return a.kind != SceneKind::Screen || (a.screen.width == b->screen.width && a.screen.height == b->screen.height);
}

double pixel_aspect(int w, int h) { return w > 0 ? (4.0 / 3.0) * static_cast<double>(h) / static_cast<double>(w) : 1.0; }

void black_frame(int w, int h, RgbFrame& out) {
    out.width = w;
    out.height = h;
    out.xrgb.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), kBlack);
    out.pixel_aspect = pixel_aspect(kScreenWidth, kScreenHeight);
}

// presenter.c scroll_steps: a map scroll between two endpoint images, sampled bilinearly in RGB,
// only when the whole overlap of the displayed columns [0, vw) is an exact translation and the
// palettes agree; new edge pixels come from the newer endpoint. False: keep the endpoint.
bool scroll_steps(const IndexedFrame& a, const IndexedFrame& b, int dx, int dy, double t, int vw, int ox, RgbFrame& out) {
    const int w = std::min(vw, a.width), h = a.height;
    if (a.width != b.width || a.height != b.height || (!dx && !dy) || std::abs(dx) >= w || std::abs(dy) >= h || a.palette != b.palette ||
        a.blank || b.blank)
        return false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int sx = x + dx, sy = y + dy;
            if (sx >= 0 && sx < w && sy >= 0 && sy < h && a.at(sx, sy) != b.at(x, y)) return false;
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const double sx = x + dx * t, sy = y + dy * t;
            const int ix = static_cast<int>(std::floor(sx)), iy = static_cast<int>(std::floor(sy));
            const double fx = sx - ix, fy = sy - iy;
            double ch[3] = {0, 0, 0};
            for (int yy = 0; yy < 2; ++yy)
                for (int xx = 0; xx < 2; ++xx) {
                    int px = ix + xx, py = iy + yy;
                    const IndexedFrame* f = &a;
                    if (px < 0 || px >= w || py < 0 || py >= h) {
                        px -= dx;
                        py -= dy;
                        f = &b;
                    }
                    px = std::clamp(px, 0, w - 1);
                    py = std::clamp(py, 0, h - 1);
                    const assets::Rgb6 c = f->palette[f->at(px, py)];
                    const double k = (xx ? fx : 1 - fx) * (yy ? fy : 1 - fy);
                    ch[0] += expand6(c.r) * k;
                    ch[1] += expand6(c.g) * k;
                    ch[2] += expand6(c.b) * k;
                }
            out.xrgb[static_cast<std::size_t>(y) * static_cast<std::size_t>(out.width) + static_cast<std::size_t>(x + ox)] =
                kBlack | static_cast<u32>(ch[0] + 0.5) << 16 | static_cast<u32>(ch[1] + 0.5) << 8 | static_cast<u32>(ch[2] + 0.5);
        }
    return true;
}

}  // namespace

Presenter::Presenter(const PresenterAssets& assets)
    : assets_(assets), history_(kPresenterHistory), leaving_(std::make_unique<Scene>()) {}

Presenter::~Presenter() = default;

void Presenter::reset() {
    head_ = 0;
    count_ = 0;
    camera_ = CameraFollow{};
}

RenderAssets Presenter::assets_for(const Scene& scene) const {
    RenderAssets ra;
    ra.game = assets_.game;
    ra.sprites = assets_.sprites;
    ra.level = scene.level < assets_.levels.size() ? &assets_.levels[scene.level] : nullptr;
    return ra;
}

// presenter_push: repeats keep their first time; a simulation view keeps the time it was
// first shown across the publications of that view (palette steps, HUD copies).
void Presenter::push(const Scene& scene, LogicalTime shown_at) {
    if (count_ && shown_at < record(count_ - 1).shown_at) reset();
    if (count_) {
        Record& last = history_[(head_ + count_ - 1) % kPresenterHistory];
        if (same_picture(last.scene, scene)) {
            // The palette is the same, so how it was reached is the first publication's.
            const PaletteChange change = last.scene.palette_change;
            last.scene = scene;
            last.scene.palette_change = change;
            return;
        }
    }
    LogicalTime view_at = shown_at;
    if (count_) {
        const Record& last = record(count_ - 1);
        if (scene.kind == SceneKind::Gameplay && last.scene.kind == SceneKind::Gameplay && last.scene.sim_frame == scene.sim_frame &&
            last.scene.sim_step == scene.sim_step && last.scene.level_epoch == scene.level_epoch)
            view_at = last.view_at;
    }
    if (count_ == kPresenterHistory) {
        head_ = (head_ + 1) % kPresenterHistory;
        --count_;
    }
    Record& r = history_[(head_ + count_) % kPresenterHistory];
    r.scene = scene;
    r.shown_at = shown_at;
    r.view_at = view_at;
    ++count_;
}

void Presenter::render(LogicalTime now, const PresenterSettings& in, RgbFrame& out) {
    PresenterSettings s = in;
    if (s.smooth_camera) s.interpolation = true;
    s.width = std::clamp(s.width & ~1, kScreenWidth, kMaxPresentWidth);
    if (!std::isfinite(s.camera_tau) || s.camera_tau < 0 || s.camera_tau > 10) s.camera_tau = 0.12;

    std::size_t available = count_;
    while (available && now < record(available - 1).shown_at) --available;
    if (!available) {
        black_frame(s.width, kScreenHeight, out);
        return;
    }
    const bool delayed = s.interpolation || s.smooth_transitions || s.smooth_fades;
    LogicalTime t = now;
    if (delayed) t = now < kPresentationDelay ? LogicalTime{} : now - kPresentationDelay;
    // Right after a reset the history may start later than the delayed time: hold its oldest
    // picture (it was on screen at or before `now`) rather than show nothing.
    if (t < record(0).shown_at) t = record(0).shown_at;
    std::size_t at = 0;
    while (at + 1 < available && record(at + 1).shown_at <= t) ++at;
    const Scene& f = record(at).scene;

    if (!delayed && s.width == kScreenWidth && s.hud != HudLayout::None) {
        // The faithful picture, unchanged.
        render_faithful(f, assets_for(f), frame_);
        out.width = frame_.width;
        out.height = frame_.height;
        out.xrgb.resize(frame_.pixels.size());
        to_xrgb(frame_, out.xrgb);
        out.pixel_aspect = pixel_aspect(frame_.width, frame_.height);
        return;
    }
    if (f.kind == SceneKind::Gameplay && assets_for(f).level)
        render_gameplay_view(at, available, t, s, out);
    else
        render_other(at, available, t, s, out);
}

void Presenter::render_gameplay_view(std::size_t at, std::size_t available, LogicalTime t, const PresenterSettings& s, RgbFrame& out) {
    const Record& r = record(at);
    const Scene& f = r.scene;
    const Record* next = at + 1 < available ? &record(at + 1) : nullptr;
    const double step_t = next ? fraction(t, r.shown_at, next->shown_at) : 0;
    const bool pair = s.smooth_transitions && next && same_transition(f, &next->scene);
    const TransitionKind kind = f.transition.kind;
    const bool world = f.game.world_valid();
    const int w = s.width;

    // Interpolation (presenter_render): between this view and the next distinct view of the
    // same level and the same kind of image: ordinary world pictures, and the cleared images of
    // the exit sequence (the walk to the pot, the tally's flying items, the walk off), whose
    // sprites are render slots with identities like any other.
    interpolate(f, f, 1, pose_);
    if (s.interpolation && kind == TransitionKind::None) {
        for (std::size_t k = at + 1; k < available; ++k) {
            const Record& b = record(k);
            if (b.scene.kind != SceneKind::Gameplay || b.scene.game.surface != f.game.surface || b.scene.transition.kind != TransitionKind::None ||
                b.scene.level_epoch != f.level_epoch)
                break;
            if (b.scene.sim_frame == f.sim_frame && b.scene.sim_step == f.sim_step) continue;
            interpolate(f, b.scene, fraction(t, r.view_at, b.view_at), pose_);
            break;
        }
    }
    // The simulation camera moves in whole tiles and culls what that step puts off screen: a
    // sprite of the older view that the newer one lacks and that lies outside the newer view's
    // window left the view (it was not removed). It is kept at its world position for this
    // interval, so it slides out with the camera instead of vanishing.
    const Scene* view = pose_.view;
    if (view != &f && assets_.sprites) {
        const GameplayScene& old = f.game;
        const GameplayScene& nv = view->game;
        const int vw = std::max<int>(nv.view_width, kViewWidth);
        bool added = false;
        std::size_t regular = 0, inserted = 0;
        for (const SceneSprite& sp : old.sprites) {
            if (sp.screen_space || sp.margin_only || sp.frame >= assets_.sprites->frame_count()) continue;
            bool kept = false;
            // Kept: the same sprite, or the same authored record now shown by a margin sprite.
            for (const SceneSprite& q : nv.sprites) kept = kept || (q.id == sp.id && q.gen == sp.gen) || (sp.object && q.object == sp.object);
            if (kept) continue;
            const int bx = sp.screen_x + old.camera_x - nv.camera_x, by = sp.screen_y + old.camera_y - nv.camera_y;
            const int cw = assets_.sprites->width(sp.frame), ch = assets_.sprites->height(sp.frame);
            if (!(bx >= vw || bx + cw <= 0 || by >= kViewHeight || by + ch <= 0)) continue;
            if (!added) {
                *leaving_ = *view;
                regular = leaving_->game.sprites.size();
                while (regular && leaving_->game.sprites[regular - 1].margin_only) --regular;
                added = true;
            }
            auto& list = leaving_->game.sprites;
            if (list.full()) break;
            // Insert before the trailing margin sources (a separate rear pass).
            for (std::size_t i = list.count; i > regular + inserted; --i) list.items[i] = list.items[i - 1];
            SceneSprite moved = sp;
            moved.screen_x = static_cast<i16>(bx);
            moved.screen_y = static_cast<i16>(by);
            list.items[regular + inserted] = moved;
            ++list.count;
            ++inserted;
        }
        if (added) {
            // Points plotted after the last regular sprite stay after the foreground.
            for (SceneDot& d : leaving_->game.dots)
                if (d.before_sprite >= regular) d.before_sprite = static_cast<u16>(regular + inserted);
            view = leaving_.get();
        }
    }

    // Camera and region window (presenter_camera, pre2_present_window).
    const double sw = std::max<int>(view->game.view_width, kViewWidth);
    double cx = pose_.x - (w - sw) / 2.0, cy = pose_.y;
    WorldRect visible{};
    GameplayRenderOptions o;
    o.width = w;
    o.backdrop = s.backdrop;
    o.hud = s.hud;
    if (world) {
        if (s.smooth_camera) follow_camera(camera_, pose_, t, w, s.camera_tau, cx, cy);
        const PresentWindow window = present_window(*view, cx, cy, w, kViewHeight);
        o.camera_set = true;
        o.camera_x = static_cast<int>(std::floor(window.x));
        o.camera_y = static_cast<int>(std::floor(window.y));
        visible = window.visible;
    } else {
        camera_.seeded = 0;
    }
    o.positions = pose_.positions;

    // Smooth transitions: the original's own timeline drawn continuously between two published
    // steps; at a step's own time the published endpoint.
    if (s.smooth_transitions) {
        const double advance = pair ? (next->scene.transition.step - f.transition.step) * step_t : 0;
        if (kind == TransitionKind::Iris && pair && step_t > 0) {
            // A true circle over the frozen source world, then the retained sprites.
            o.transition = TransitionDraw::Circle;
            o.transition_value = f.transition.radius + (next->scene.transition.radius - f.transition.radius) * step_t;
        } else if (kind == TransitionKind::ColumnReveal) {
            // One curtain opening from the centre over the whole width; its half-width is the
            // original's right edge (16 of 320 pixels per step), mirrored on the left.
            o.transition = TransitionDraw::Curtain;
            o.transition_value = (f.transition.step + advance) * w / 20.0;
        } else if (kind == TransitionKind::StaggeredBlocks && pair && step_t > 0) {
            o.transition = TransitionDraw::Bands;   // ten rows per step from the top and the bottom
            o.transition_value = 10.0 * (f.transition.step + advance);
        }
    }

    render_gameplay(*view, assets_for(*view), o, frame_);
    out.width = w;
    out.height = kScreenHeight;
    out.pixel_aspect = pixel_aspect(kScreenWidth, kScreenHeight);
    out.xrgb.resize(static_cast<std::size_t>(w) * kScreenHeight);
    // The palette of the picture on screen at the sampled time.
    frame_.palette = f.palette;
    frame_.blank = f.blank;
    std::array<u32, 256> lut;
    if (fade_lut_at(at, available, t, s, lut)) {
        for (std::size_t i = 0; i < frame_.pixels.size() && i < out.xrgb.size(); ++i) out.xrgb[i] = lut[frame_.pixels[i]];
    } else {
        to_xrgb(frame_, out.xrgb);
    }
    if (!world || f.blank) return;
    // Outside the region's visible world: literal black, not DAC entry 0.
    const int ph = s.hud == HudLayout::None ? kScreenHeight : kViewHeight;
    for (int y = 0; y < ph; ++y) {
        const int wy = o.camera_y + y;
        const bool row_out = wy < visible.y0 || wy >= visible.y1;
        for (int x = 0; x < w; ++x) {
            const int wx = o.camera_x + x;
            if (row_out || wx < visible.x0 || wx >= visible.x1) out.xrgb[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] = kBlack;
        }
    }
}

// The ring pixel a Ring screen shows at its window's top-left.
static int ring_origin(const Scene& s) { return static_cast<int>(s.screen.ring.start) * 8 + s.screen.ring.pel; }

bool Presenter::fade_lut_at(std::size_t at, std::size_t available, LogicalTime t, const PresenterSettings& s, std::array<u32, 256>& lut) const {
    const Record& r = record(at);
    const Record* next = at + 1 < available ? &record(at + 1) : nullptr;
    if (!s.smooth_fades || !next) return false;
    if (!r.scene.palette_ahead) {
        // A fade whose steps are one delay apart or less (gameplay lights): the pair blend.
        const double fade_t = fade_fraction(t, r.shown_at, next->shown_at);
        if (fade_t <= 0 || !fade_pair(r.scene, &next->scene)) return false;
        lut = fade_lut(r.scene, &next->scene, fade_t);
        return true;
    }
    // An entry's last change lies at the oldest record of the run that shows its colour while the
    // look-aheads keep it moving (its pass began there); where the fade began with it, that is the
    // first record that expects it to change.
    std::array<LogicalTime, 256> since{};
    for (std::size_t e = 0; e < 256; ++e) {
        std::size_t k = at;
        while (k > 0) {
            const Scene& before = record(k - 1).scene;
            if (!before.palette_ahead || before.palette_ahead->retraces[e] == 0 || !(before.palette[e] == r.scene.palette[e]) || !continues(before, record(k).scene)) break;
            --k;
        }
        since[e] = record(k).shown_at;
    }
    lut = ramp_lut(r.scene, t, since);
    return true;
}

// Screens and every picture that is not a gameplay world: the original picture centred with
// literal black sides (pictures taller than 200 rows keep their size); the world map and the
// MODE / ENTER CODE screens fill a wider output (screens.hpp render_ring_wide); palette fades
// and map scrolls smoothed between published steps.
void Presenter::render_other(std::size_t at, std::size_t available, LogicalTime t, const PresenterSettings& s, RgbFrame& out) {
    const Record& r = record(at);
    const Scene& f = r.scene;
    const Record* next = at + 1 < available ? &record(at + 1) : nullptr;
    const double step_t = next ? fraction(t, r.shown_at, next->shown_at) : 0;
    const bool pair = s.smooth_transitions && next && same_transition(f, &next->scene);
    camera_.seeded = 0;

    const bool wide_ring = render_ring_wide(f, assets_for(f), s.width, RingLayers::All, frame_);
    if (!wide_ring) render_faithful(f, assets_for(f), frame_);
    const int ow = std::max(s.width, frame_.width), oh = frame_.height, ox = (ow - frame_.width) / 2;
    out.width = ow;
    out.height = oh;
    out.pixel_aspect = pixel_aspect(frame_.width, frame_.height);
    out.xrgb.assign(static_cast<std::size_t>(ow) * static_cast<std::size_t>(oh), kBlack);
    if (frame_.blank) return;

    // Palette fade: every changing entry blended between the two published palettes.
    std::array<u32, 256> lut;
    if (!fade_lut_at(at, available, t, s, lut)) lut = fade_lut(f, nullptr, 0);
    for (int y = 0; y < frame_.height; ++y)
        for (int x = 0; x < frame_.width; ++x)
            out.xrgb[static_cast<std::size_t>(y) * static_cast<std::size_t>(ow) + static_cast<std::size_t>(x + ox)] = lut[frame_.at(x, y)];

    if (pair && step_t > 0 && f.transition.kind == TransitionKind::MapScroll && wide_ring) {
        // The window moved along the ring by dx + 320 * dy pixels (dx is a few pixels, so the
        // split is unique). The world map is one layer and moves as a whole; on the MODE and
        // ENTER CODE screens only the background moves and the text stays where it is.
        const bool map = f.screen.ring.screen == RingScreen::WorldMap;
        const RingLayers layers = map ? RingLayers::All : RingLayers::Background;
        if (!render_ring_wide(next->scene, assets_for(next->scene), s.width, layers, next_frame_)) return;
        const int span = static_cast<int>(kDisplayRingPixels);
        int d = (ring_origin(next->scene) - ring_origin(f)) % span;
        if (d < -span / 2) d += span;
        if (d >= span / 2) d -= span;
        const int dy = static_cast<int>(std::lround(d / 320.0)), dx = d - 320 * dy;
        if (map) {
            scroll_steps(frame_, next_frame_, dx, dy, step_t, frame_.width, 0, out);
        } else if (render_ring_wide(f, assets_for(f), s.width, layers, layer_) &&
                   scroll_steps(layer_, next_frame_, dx, dy, step_t, layer_.width, 0, out)) {
            for (int y = 0; y < frame_.height; ++y)
                for (int x = 0; x < frame_.width; ++x)
                    if (const u8 c = frame_.at(x, y); (c & 0x0C) != 0)
                        out.xrgb[static_cast<std::size_t>(y) * static_cast<std::size_t>(ow) + static_cast<std::size_t>(x)] = lut[c];
        }
    } else if (pair && step_t > 0 && f.transition.kind == TransitionKind::MapScroll) {
        render_faithful(next->scene, assets_for(next->scene), next_frame_);
        const int dx = next->scene.transition.centre_x - f.transition.centre_x;
        const int dy = next->scene.transition.centre_y - f.transition.centre_y;
        const int vw = f.kind == SceneKind::Screen && f.screen.kind == ScreenKind::Ring ? f.screen.ring.visible_width : frame_.width;
        scroll_steps(frame_, next_frame_, dx, dy, step_t, vw, ox, out);
    }
}

}  // namespace pre2::render
