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

// A record the follow camera frames: a gameplay picture of the world.
bool camera_record(const Scene& s) { return s.kind == SceneKind::Gameplay && s.game.world_valid(); }

// Two gameplay records of one simulation view (presenter_push's view rule) framed alike. The
// simulation's step does not advance during the wipe and the reveal of a respawn or cave, so the
// revealed image (a new camera, flagged camera_cut) shares the view of the wipe before it.
bool same_framing(const Scene& a, const Scene& b) {
    return a.sim_frame == b.sim_frame && a.sim_step == b.sim_step && a.level_epoch == b.level_epoch && a.game.camera_cut == b.game.camera_cut &&
           a.game.camera_x == b.game.camera_x && a.game.camera_y == b.game.camera_y && a.game.reach_x == b.game.reach_x &&
           a.game.reach_y == b.game.reach_y;
}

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

// The facts the follow camera reads, in one place. The limits: the region's bounds, the camera
// band's floor (no row at or below (camera_band_row + 11) * 16 + 16), and the world the lists are
// complete for (the simulation's window grown by the reach). The simulation's camera is the
// camera (centred) on an axis where nothing else may be shown or where the game's rules depend
// on its view: a locked room, an axis without reach (a frozen or uncaptured image), the X of a
// level without horizontal follow (LevelFlags 2) and the Y of a forced vertical scroll (LevelFlags
// 4: the death rule there depends on the simulation's view top).
FollowView follow_view(const Scene& scene, int view_w, int view_h) {
    const GameplayScene& g = scene.game;
    FollowView v;
    v.view_w = view_w;
    v.view_h = view_h;
    v.subject = g.subject.present;
    v.x = g.subject.x;
    v.y = g.subject.y;
    v.grounded = g.subject.grounded;
    v.flying = g.subject.flying;
    v.held = g.subject.held;
    v.look = g.subject.look;
    v.sim_x = g.camera_x;
    v.sim_y = g.camera_y;
    v.sim_w = std::max<int>(g.view_width, kViewWidth);
    const AuthoredRegion region = region_for_view(scene);
    v.bounds = region.bounds;
    v.floor_y = (g.camera_band_row + 11) * 16 + 16;
    v.coverage = {g.camera_x - g.reach_x, g.camera_x + v.sim_w + g.reach_x, g.camera_y - g.reach_y, g.camera_y + g.view_height + g.reach_y};
    v.sim_axis_x = region.fixed_screen || g.reach_x == 0 || (g.level_flags & 2) != 0;
    v.sim_axis_y = region.fixed_screen || g.reach_y == 0 || (g.level_flags & 4) != 0;
    return v;
}

Presenter::Presenter(const PresenterAssets& assets) : assets_(assets), history_(kPresenterHistory) {}

Presenter::~Presenter() = default;

void Presenter::reset() {
    head_ = 0;
    count_ = 0;
    debug_ = CameraDebug{};
}

// The follow state of record k from record k - 1's (already computed for this field).
void Presenter::follow_record(std::size_t k, int w, int h) {
    Record& r = record(k);
    r.follow_ok = true;
    r.follow_w = w;
    r.follow_h = h;
    r.follow_cut = false;
    r.follow = FollowState{};
    if (!camera_record(r.scene)) return;
    const Record* p = k > 0 ? &record(k - 1) : nullptr;
    const bool run = p && camera_record(p->scene) && p->scene.level_epoch == r.scene.level_epoch && p->follow.valid;
    if (run && same_framing(p->scene, r.scene)) {   // another publication of the same view
        r.follow = p->follow;
        r.follow_cut = p->follow_cut;
        return;
    }
    bool cut = !run;
    if (run) {
        // The simulation flags the first World image composed into each of its two images after
        // a cut: only the first of two consecutive flagged views begins the new framing.
        const bool flagged = r.scene.game.camera_cut != CameraCut::None, before = p->scene.game.camera_cut != CameraCut::None;
        cut = (flagged && !before) || region_for_view(p->scene).id != region_for_view(r.scene).id;
    }
    if (!cut && r.scene.transition.kind != TransitionKind::None) {
        // A transition picture: the frozen iris world or a wipe over the view before. The camera
        // does not move while it lasts.
        r.follow = p->follow;
        return;
    }
    FollowView v = follow_view(r.scene, w, h);
    v.cut = cut;
    r.follow = follow_step(run ? p->follow : FollowState{}, v);
    r.follow_cut = cut;
}

void Presenter::update_follow(std::size_t count, int w, int h) {
    for (std::size_t k = 0; k < count; ++k) {
        const Record& r = record(k);
        if (!r.follow_ok || r.follow_w != w || r.follow_h != h) follow_record(k, w, h);
    }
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
            last.follow_ok = false;   // decided again from the scene as it now is (nothing follows it)
            if (follow_w_) update_follow(count_, follow_w_, follow_h_);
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
    r.follow_ok = false;
    ++count_;
    // The camera of the new view is decided now, from the state before it, for the play field in
    // use, so that it never depends on how often pictures are rendered.
    if (follow_w_) update_follow(count_, follow_w_, follow_h_);
}

void Presenter::render(LogicalTime now, const PresenterSettings& in, RgbFrame& out) {
    PresenterSettings s = in;
    if (s.smooth_camera) s.interpolation = true;
    s.width = std::clamp(s.width & ~1, kScreenWidth, kMaxPresentWidth);
    debug_.gameplay = false;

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
    if (s.smooth_camera) {
        follow_w_ = s.width;
        follow_h_ = s.hud == HudLayout::None ? kScreenHeight : kViewHeight;
        update_follow(count_, follow_w_, follow_h_);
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
    // sprite with its own id: GameplayScene reach_x / reach_y), so the newer view is complete
    // and is shown as published.
    interpolate(f, f, 1, pose_);
    const Record* to = &r;   // the interval's newer view (r itself when there is none)
    if (s.interpolation && kind == TransitionKind::None) {
        for (std::size_t k = at + 1; k < available; ++k) {
            const Record& b = record(k);
            if (b.scene.kind != SceneKind::Gameplay || b.scene.game.surface != f.game.surface || b.scene.transition.kind != TransitionKind::None ||
                b.scene.level_epoch != f.level_epoch)
                break;
            if (b.scene.sim_frame == f.sim_frame && b.scene.sim_step == f.sim_step) continue;
            interpolate(f, b.scene, fraction(t, r.view_at, b.view_at), pose_);
            to = &b;
            break;
        }
    }
    const Scene* view = pose_.view;
    const Record& shown = view == &f ? r : *to;
    const int ph = s.hud == HudLayout::None ? kScreenHeight : kViewHeight;
    const bool follow = s.smooth_camera && world && r.follow.valid && to->follow.valid;

    // The camera and the world the region lets the picture show. The follow camera: the states
    // of the two views interpolated with the sprites' alpha (no interpolation into a cut), its
    // limits are its own; the region only masks. Otherwise the simulation's camera (interpolated
    // with the sprites), its window centred and placed in the region (pre2_present_window).
    WorldRect visible{};
    GameplayRenderOptions o;
    o.width = w;
    o.backdrop = s.backdrop;
    o.hud = s.hud;
    bool lerp = false;   // the camera is interpolated between the two views
    if (world) {
        double cx = 0, cy = 0;
        if (follow) {
            lerp = pose_.interpolated && !to->follow_cut;
            if (lerp) {
                cx = r.follow.x + (to->follow.x - r.follow.x) * pose_.alpha;
                cy = r.follow.y + (to->follow.y - r.follow.y) * pose_.alpha;
            } else {
                cx = shown.follow.x;
                cy = shown.follow.y;
            }
            visible = region_for_view(*view).bounds;
            o.free_camera = true;
        } else {
            const double sw = std::max<int>(view->game.view_width, kViewWidth);
            const PresentWindow window = present_window(*view, pose_.x - (w - sw) / 2.0, pose_.y, w, kViewHeight);
            cx = window.x;
            cy = window.y;
            visible = window.visible;
            lerp = pose_.interpolated;
        }
        o.camera_set = true;
        o.camera_x = cx;
        o.camera_y = cy;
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
    if (!world) return;
    const RasterOrigin raster = gameplay_raster(view->game, o);
    fill_debug(shown, r, *to, o, raster, visible, follow);
    debug_.camera_interpolated = lerp;
    if (f.blank) return;
    // Outside the region's visible world: literal black, not DAC entry 0. The world pixel of a
    // picture pixel is the tile raster's (the same integer camera as the renderer's).
    for (int y = 0; y < ph; ++y) {
        const int wy = raster.y + y;
        const bool row_out = wy < visible.y0 || wy >= visible.y1;
        for (int x = 0; x < w; ++x) {
            const int wx = raster.x + x;
            if (row_out || wx < visible.x0 || wx >= visible.x1) out.xrgb[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] = kBlack;
        }
    }
}

void Presenter::fill_debug(const Record& shown, const Record& from, const Record& to, const GameplayRenderOptions& o, const RasterOrigin& raster,
                           const WorldRect& visible, bool follow) {
    const Scene& view = shown.scene;
    const GameplayScene& g = view.game;
    CameraDebug& d = debug_;
    d.gameplay = true;
    d.follow = follow;
    d.sim_frame = view.sim_frame;
    d.sim_step = view.sim_step;
    d.level_epoch = view.level_epoch;
    d.interpolated = pose_.interpolated;
    d.alpha = pose_.alpha;
    d.camera_x = o.camera_x;
    d.camera_y = o.camera_y;
    d.raster_x = raster.x;
    d.raster_y = raster.y;
    d.shake = follow ? g.shake_rows : 0;
    d.view_w = o.width;
    d.view_h = o.hud == HudLayout::None ? kScreenHeight : kViewHeight;
    const FollowView fv = follow_view(view, d.view_w, d.view_h);
    d.sim = {fv.sim_x, fv.sim_x + fv.sim_w, fv.sim_y, fv.sim_y + g.view_height};
    d.coverage = fv.coverage;
    d.bounds = fv.bounds;
    d.visible = visible;
    d.bands = follow_bands(d.view_w, d.view_h);
    d.from = follow ? (pose_.interpolated ? from.follow : shown.follow) : FollowState{};
    d.to = follow ? (pose_.interpolated ? to.follow : shown.follow) : FollowState{};
    const FollowState& st = shown.follow;
    d.fall_line = follow ? static_cast<int>(std::lround(st.fall_line)) + (d.bands.air_bottom - kAirBottom) : d.bands.air_bottom;
    d.catch_x = follow ? st.catch_x : 0;
    d.catch_y = follow ? st.catch_y : 0;
    d.subject = g.subject.present;
    d.subject_x = g.subject.x;
    d.subject_y = g.subject.y;
    d.grounded = g.subject.grounded;
    d.flying = g.subject.flying;
    d.held = g.subject.held;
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
        // The player as his sprite is placed (interpolated like it).
        if (s.slot == 1 && !s.screen_space && p.moved)
            for (const SpritePosition& q : pose_.positions)
                if (q.id == s.id) {
                    d.subject_x = q.x;
                    d.subject_y = q.y;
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
