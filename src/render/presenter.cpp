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
// The MODE / ENTER CODE text is drawn in colour bits 2-3 over the background's bits 0-1.
constexpr u8 kCaptionColours = 0x0C;
static_assert(kMaxPresentWidth <= kMaxSceneWidth, "margin sources are recorded for presentations up to kMaxSceneWidth");

// presenter.c fraction: the position of t in [a, b], 0 when the interval is empty.
double fraction(LogicalTime t, LogicalTime a, LogicalTime b) {
    if (t <= a || b <= a) return 0;
    if (t >= b) return 1;
    return (t - a).seconds() / (b - a).seconds();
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
    auto colors = display_palette(a.palette);
    if (b) colors = def::fade_palette(colors, display_palette(b->palette), t);
    return def::xrgb_table(colors);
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
    auto colors = display_palette(f.palette);
    for (std::size_t e = 0; e < 256; ++e) {
        if (a.retraces[e] == 0) continue;
        LogicalTime to = a.first_at;
        for (u16 n = 1; n < a.retraces[e]; ++n) to = to + kRetrace;
        const LogicalTime from = since[e];
        if (to > from) colors[e] = def::fade_color(colors[e], display_color(a.next[e]), fraction(t, from, to));
    }
    return def::xrgb_table(colors);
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

// presenter.c scroll_steps: a map scroll between two endpoint images (`b` is `a` moved by
// (-shift_x, -shift_y)), sampled bilinearly in RGB, only when the whole overlap of the displayed
// columns [0, vw) is an exact translation and the palettes agree; new edge pixels come from the
// newer endpoint. False: keep the endpoint.
bool scroll_steps(const IndexedFrame& a, const IndexedFrame& b, int shift_x, int shift_y, double t, int vw, int ox, RgbFrame& out) {
    const int w = std::min(vw, a.width), h = a.height;
    if (a.width != b.width || a.height != b.height || (!shift_x && !shift_y) || std::abs(shift_x) >= w || std::abs(shift_y) >= h || a.palette != b.palette ||
        a.blank || b.blank)
        return false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int sx = x + shift_x, sy = y + shift_y;
            if (sx >= 0 && sx < w && sy >= 0 && sy < h && a.at(sx, sy) != b.at(x, y)) return false;
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const double sx = x + shift_x * t, sy = y + shift_y * t;
            const int ix = static_cast<int>(std::floor(sx)), iy = static_cast<int>(std::floor(sy));
            const double fx = sx - ix, fy = sy - iy;
            double sum[3] = {0, 0, 0};
            for (int yy = 0; yy < 2; ++yy)
                for (int xx = 0; xx < 2; ++xx) {
                    int px = ix + xx, py = iy + yy;
                    const IndexedFrame* f = &a;
                    if (px < 0 || px >= w || py < 0 || py >= h) {
                        px -= shift_x;
                        py -= shift_y;
                        f = &b;
                    }
                    px = std::clamp(px, 0, w - 1);
                    py = std::clamp(py, 0, h - 1);
                    const assets::Rgb6 c = f->palette[f->at(px, py)];
                    const double k = (xx ? fx : 1 - fx) * (yy ? fy : 1 - fy);
                    sum[0] += expand6(c.r) * k;
                    sum[1] += expand6(c.g) * k;
                    sum[2] += expand6(c.b) * k;
                }
            out.xrgb[static_cast<std::size_t>(y) * static_cast<std::size_t>(out.width) + static_cast<std::size_t>(x + ox)] =
                kBlack | static_cast<u32>(sum[0] + 0.5) << 16 | static_cast<u32>(sum[1] + 0.5) << 8 | static_cast<u32>(sum[2] + 0.5);
        }
    return true;
}

}  // namespace

Presenter::Presenter(const PresenterAssets& assets) : assets_(assets), history_(kPresenterHistory) {}

Presenter::~Presenter() = default;

void Presenter::reset() {
    history_.reset();
    debug_ = CameraDebug{};
}

LogicalTime Presenter::view_time(const Scene& scene, LogicalTime at) const {
    if (!history_.latest()) return at;
    const Record& last = *history_.latest();
    const bool same_view = scene.kind == SceneKind::Gameplay && last.scene.kind == SceneKind::Gameplay && last.scene.sim_frame == scene.sim_frame &&
                           last.scene.sim_step == scene.sim_step && last.scene.level_epoch == scene.level_epoch;
    return same_view ? last.view_at : at;
}

bool Presenter::shows(const Scene& scene) const { return history_.latest() && same_picture(history_.latest()->scene, scene); }

void Presenter::set_ahead(const Scene& scene, LogicalTime at) {
    history_.predict(scene, at, view_time(scene, at));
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
    if (history_.latest() && shown_at < newest_time()) debug_ = CameraDebug{};
    history_.publish(scene, shown_at, view_time(scene, shown_at), [](Scene& last, const Scene& next) {
        if (!same_picture(last, next)) return false;
        const PaletteChange change = last.palette_change;
        last = next;
        last.palette_change = change;
        return true;
    });
}

void Presenter::render(LogicalTime now, const PresenterSettings& in, RgbFrame& out, const def::ScenePack* pack) {
    PresenterSettings s = in;
    s.width = std::clamp(s.width & ~1, kScreenWidth, kMaxPresentWidth);
    debug_.gameplay = false;
    layers_.mapped_level = -1;
    layers_.addresses.clear();
    layers_.pack.reset(0);
    layers_.pack.pack = pack;
    layers_.pack.seconds = now.seconds();

    const bool smooth = s.interpolation || s.smooth_transitions || s.smooth_fades;
    LogicalTime target = now;
    if (smooth && !s.run_ahead) target = now < kPresentationDelay ? LogicalTime{} : now - kPresentationDelay;
    const auto window = history_.select(now, target, smooth && s.run_ahead);
    if (!window) {
        black_frame(s.width, kScreenHeight, out);
        return;
    }
    const auto [at, available, t] = *window;
    const Scene& f = record(at).scene;

    if (f.kind == SceneKind::Gameplay && !f.blank && f.game.world_valid() && f.level < 16 &&
        (s.tile_levels & (1u << f.level)) && assets_for(f).level) {
        layers_.mapped_level = f.level;
        layers_.addresses.assign(std::size_t(s.width) * kScreenHeight, -1);
    }
    if (pack || layers_.mapped_level >= 0) layers_.colours = fade_lut(f, nullptr, 0);
    if (!smooth && s.width == kScreenWidth && s.hud != HudLayout::None) {
        // The faithful picture, unchanged.
        if (f.kind == SceneKind::Gameplay) render_gameplay(f, assets_for(f), {}, frame_, &layers_);
        else render_faithful(f, assets_for(f), frame_, &layers_);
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
    // A sprite culled by the simulation's window is still in the newer view's list (as a margin
    // sprite with its own id), so the newer view is complete
    // and is shown as published.
    interpolate(f, f, 1, pose_);
    if (s.interpolation && kind == TransitionKind::None) {
        for (std::size_t k = at + 1; k < available; ++k) {
            const Record& b = record(k);
            if (b.scene.kind != SceneKind::Gameplay || b.scene.game.surface != f.game.surface || b.scene.transition.kind != TransitionKind::None ||
                b.scene.level_epoch != f.level_epoch)
                break;
            if (b.scene.sim_frame == f.sim_frame && b.scene.sim_step == f.sim_step) continue;
            const double alpha = fraction(t, r.view_at, b.view_at);
            if (k == history_.size()) approach(f, b.scene, alpha, live_, pose_);   // the picture set ahead
            else interpolate(f, b.scene, alpha, pose_);
            break;
        }
    }
    const Scene* view = pose_.view;
    const int ph = s.hud == HudLayout::None ? kScreenHeight : kViewHeight;

    // The camera and the world the region lets the picture show: the simulation's camera
    // (interpolated with the sprites), its window centred and placed in the region
    // (pre2_present_window).
    WorldRect visible{};
    GameplayRenderOptions o;
    o.width = w;
    o.backdrop = s.backdrop;
    o.hud = s.hud;
    bool lerp = false;   // the camera is interpolated between the two views
    if (world) {
        const double sw = std::max<int>(view->game.view_width, kViewWidth);
        const PresentWindow window = present_window(*view, pose_.x - (w - sw) / 2.0, pose_.y, w, ph);
        visible = window.visible;
        lerp = pose_.interpolated;
        o.camera_set = true;
        o.camera_x = window.x;
        o.camera_y = window.y;
        if (w > kScreenWidth) o.backdrop_left = raster_camera(pose_.x) - raster_camera(window.x);
    }
    o.positions = pose_.positions;
    // At a published endpoint the original foreground requests still apply.
    // Rebuild their neighbourhoods only when sampling between views.
    o.interpolating = pose_.interpolated;
    o.decoded_sprites = true;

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

    render_gameplay(*view, assets_for(*view), o, frame_, &layers_);
    out.width = w;
    out.height = kScreenHeight;
    out.pixel_aspect = pixel_aspect(kScreenWidth, kScreenHeight);
    out.xrgb.resize(static_cast<std::size_t>(w) * kScreenHeight);
    // The palette of the picture on screen at the sampled time.
    frame_.palette = f.palette;
    frame_.blank = f.blank;
    std::array<u32, 256> lut;
    if (fade_lut_at(at, available, t, s, lut)) {
        if (layers_.mapped_level >= 0 || layers_.pack.pack) layers_.colours = lut;
        for (std::size_t i = 0; i < frame_.pixels.size() && i < out.xrgb.size(); ++i) out.xrgb[i] = lut[frame_.pixels[i]];
    } else {
        to_xrgb(frame_, out.xrgb);
    }
    if (!world) return;
    const RasterOrigin raster = gameplay_raster(view->game, o);
    fill_debug(*view, o, raster, visible);
    debug_.camera_interpolated = lerp;
    if (f.blank) return;
    // Outside the region's visible world: literal black, not DAC entry 0. The world pixel of a
    // picture pixel is the tile raster's (the same integer camera as the renderer's).
    const int left = std::clamp(visible.x0 - raster.x, 0, w);
    const int right = std::clamp(visible.x1 - raster.x, left, w);
    for (int y = 0; y < ph; ++y) {
        u32* row = out.xrgb.data() + y * w;
        const bool clipped = raster.y + y < visible.y0 || raster.y + y >= visible.y1;
        if (layers_.mapped_level >= 0) {
            auto* map = layers_.addresses.data() + y * w;
            std::fill_n(map, clipped ? w : left, -1);
            std::fill(map + right, map + w, -1);
        }
        if (!layers_.pack.heads.empty()) {
            auto* heads = layers_.pack.heads.data() + y * w;
            std::fill_n(heads, clipped ? w : left, -1);
            std::fill(heads + right, heads + w, -1);
        }
        if (clipped) {
            std::fill_n(row, w, kBlack);
        } else {
            std::fill_n(row, left, kBlack);
            std::fill(row + right, row + w, kBlack);
        }
    }
}

void Presenter::fill_debug(const Scene& view, const GameplayRenderOptions& o, const RasterOrigin& raster, const WorldRect& visible) {
    const GameplayScene& g = view.game;
    CameraDebug& d = debug_;
    d.gameplay = true;
    d.sim_frame = view.sim_frame;
    d.sim_step = view.sim_step;
    d.level_epoch = view.level_epoch;
    d.interpolated = pose_.interpolated;
    d.alpha = pose_.alpha;
    d.camera_x = o.camera_x;
    d.camera_y = o.camera_y;
    d.raster_x = raster.x;
    d.raster_y = raster.y;
    d.view_w = o.width;
    d.view_h = o.hud == HudLayout::None ? kScreenHeight : kViewHeight;
    const int sim_w = std::max<int>(g.view_width, kViewWidth);
    d.sim = {g.camera_x, g.camera_x + sim_w, g.camera_y, g.camera_y + g.view_height};
    d.bounds = region_for_view(view).bounds;
    d.visible = visible;
    d.modern = g.modern;
    gameplay_placements(view, assets_for(view), o, placements_);
    d.sprites.clear();
    for (const SpritePlacement& p : placements_) {
        const SceneSprite& s = g.sprites[p.index];
        CameraDebugSprite c;
        c.id = s.id;
        c.slot = s.slot;
        c.margin = s.margin_only;
        c.attached = s.attached;
        c.screen_space = s.screen_space;
        c.moved = p.moved;
        c.x = p.x;
        c.y = p.y;
        c.w = p.w;
        c.h = p.h;
        c.anchor_x = p.anchor_x;
        c.anchor_y = p.anchor_y;
        c.world_x = s.world_x;
        c.world_y = s.world_y;
        c.screen_x = s.screen_x;
        c.screen_y = s.screen_y;
        d.sprites.push_back(c);
    }
}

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
// MODE / ENTER CODE screens fill a wider output (screens.hpp render_scroll_wide); palette fades
// and map scrolls smoothed between published steps.
void Presenter::render_other(std::size_t at, std::size_t available, LogicalTime t, const PresenterSettings& s, RgbFrame& out) {
    const Record& r = record(at);
    const Scene& f = r.scene;
    const Record* next = at + 1 < available ? &record(at + 1) : nullptr;
    const double step_t = next ? fraction(t, r.shown_at, next->shown_at) : 0;
    const bool pair = s.smooth_transitions && next && same_transition(f, &next->scene);

    const bool wide_scroll = render_scroll_wide(f, assets_for(f), s.width, ScrollLayers::All, frame_, &layers_.pack);
    if (!wide_scroll) render_faithful(f, assets_for(f), frame_, &layers_);
    const int ow = std::max(s.width, frame_.width), oh = frame_.height, ox = (ow - frame_.width) / 2;
    out.width = ow;
    out.height = oh;
    out.pixel_aspect = pixel_aspect(frame_.width, frame_.height);
    out.xrgb.assign(static_cast<std::size_t>(ow) * static_cast<std::size_t>(oh), kBlack);
    if (frame_.blank) return;

    // Palette fade: every changing entry blended between the two published palettes.
    std::array<u32, 256> lut;
    if (!fade_lut_at(at, available, t, s, lut)) lut = fade_lut(f, nullptr, 0);
    if (layers_.pack.pack) layers_.colours = lut;
    if (!layers_.pack.heads.empty() && ow != frame_.width) {
        std::vector<int> centered(std::size_t(ow) * oh, -1);
        for (int y = 0; y < oh; ++y)
            std::copy_n(layers_.pack.heads.data() + y * frame_.width, frame_.width, centered.data() + y * ow + ox);
        layers_.pack.heads.swap(centered);
    }
    for (int y = 0; y < frame_.height; ++y)
        for (int x = 0; x < frame_.width; ++x)
            out.xrgb[static_cast<std::size_t>(y) * static_cast<std::size_t>(ow) + static_cast<std::size_t>(x + ox)] = lut[frame_.at(x, y)];

    if (pair && step_t > 0 && f.transition.kind == TransitionKind::MapScroll && wide_scroll) {
        // The map moves as one layer. The captions stay in place over the moving motif.
        const bool map = f.screen.scroll.screen == ScrollScreen::WorldMap;
        const ScrollLayers layers = map ? ScrollLayers::All : ScrollLayers::Background;
        if (!render_scroll_wide(next->scene, assets_for(next->scene), s.width, layers, next_frame_)) return;
        const int shift_x = next->scene.screen.scroll.x - f.screen.scroll.x;
        const int shift_y = next->scene.screen.scroll.y - f.screen.scroll.y;
        if (map) {
            scroll_steps(frame_, next_frame_, shift_x, shift_y, step_t, frame_.width, 0, out);
        } else if (render_scroll_wide(f, assets_for(f), s.width, layers, layer_) &&
                   scroll_steps(layer_, next_frame_, shift_x, shift_y, step_t, layer_.width, 0, out)) {
            for (int y = 0; y < frame_.height; ++y)
                for (int x = 0; x < frame_.width; ++x)
                    if (const u8 c = frame_.at(x, y); (c & kCaptionColours) != 0)
                        out.xrgb[static_cast<std::size_t>(y) * static_cast<std::size_t>(ow) + static_cast<std::size_t>(x)] = lut[c];
        }
    } else if (pair && step_t > 0 && f.transition.kind == TransitionKind::MapScroll) {
        if (f.screen.scroll.screen == ScrollScreen::WorldMap) layers_.pack.reset(0);
        render_faithful(next->scene, assets_for(next->scene), next_frame_);
        const int shift_x = next->scene.transition.centre_x - f.transition.centre_x;
        const int shift_y = next->scene.transition.centre_y - f.transition.centre_y;
        const int vw = f.kind == SceneKind::Screen && f.screen.kind == ScreenKind::Scroll ? kClassicScrollWidth : frame_.width;
        scroll_steps(frame_, next_frame_, shift_x, shift_y, step_t, vw, ox, out);
    }
}

}  // namespace pre2::render
