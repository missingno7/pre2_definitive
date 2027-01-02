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

// Palette fades (setting smooth_effects). Two consecutive published pictures are blended when the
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

// The motif's wrapped and stale rows can break a translation, so blend only a matching overlap.
// The sampled palette also applies to the pixels entering from the newer endpoint.
bool scroll_motif(const IndexedFrame& a, const IndexedFrame& b, int shift_x, int shift_y, double t, int w,
                  const std::array<u32, 256>& lut, RgbFrame& out) {
    const int h = a.height;
    if (a.width != b.width || a.height != b.height || (!shift_x && !shift_y) || std::abs(shift_x) >= w || std::abs(shift_y) >= h ||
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
                    const u32 c = lut[f->at(px, py)];
                    const double k = (xx ? fx : 1 - fx) * (yy ? fy : 1 - fy);
                    sum[0] += ((c >> 16) & 255) * k;
                    sum[1] += ((c >> 8) & 255) * k;
                    sum[2] += (c & 255) * k;
                }
            out.xrgb[static_cast<std::size_t>(y) * out.width + x] =
                kBlack | static_cast<u32>(sum[0] + 0.5) << 16 | static_cast<u32>(sum[1] + 0.5) << 8 | static_cast<u32>(sum[2] + 0.5);
        }
    return true;
}

// Scroll the authored map strip, after its indexed and packed layers have been composed.
// The spare source column provides the entering pixels even on the first frame of the scroll.
void sample_map_scroll(RgbFrame& out, double fraction, int density) {
    const int pitch = out.width;
    const int width = pitch - density;
    const int columns = width == kScreenWidth * density ? kClassicScrollWidth * density : width;
    const double shift = fraction * density;
    const int whole = std::min(density - 1, static_cast<int>(shift));
    const double blend = shift - whole;
    for (int y = 0; y < out.height; ++y) {
        const u32* source = out.xrgb.data() + std::size_t(y) * pitch + whole;
        u32* row = out.xrgb.data() + std::size_t(y) * width;
        for (int x = 0; x < columns; ++x) {
            const u32 a = source[x], b = source[x + 1];
            u32 rgb = kBlack;
            for (int channel : {0, 8, 16}) {
                const double c = ((a >> channel) & 255) * (1 - blend) + ((b >> channel) & 255) * blend;
                rgb |= static_cast<u32>(c + 0.5) << channel;
            }
            row[x] = rgb;
        }
        // The narrow map's rightmost VGA byte is outside the scroll.
        for (int x = columns; x < width; ++x)
            row[x] = out.xrgb[std::size_t(y) * pitch + x + density];
    }
    out.width = width;
    out.xrgb.resize(std::size_t(width) * out.height);
}

// A transition at time t over a play field `w` x `ph` pixels, in the original's own pace. `next` is the
// publication after f. Its first step grows from the open picture over the time that leads to it.
// Returns the scene that describes it, null for none.
const Scene* open_transition(const Scene& f, LogicalTime shown, const Scene* next, LogicalTime next_shown, LogicalTime t, int w, int ph,
                             const GameplayRenderOptions& o, Opening& out) {
    const auto closes = [](TransitionKind k) { return k == TransitionKind::Iris || k == TransitionKind::StaggeredBlocks; };
    const bool begins = next && f.transition.kind == TransitionKind::None && closes(next->transition.kind) && next->kind == SceneKind::Gameplay &&
                        next->level_epoch == f.level_epoch && !next->blank;
    const Scene& scene = begins ? *next : f;
    const Transition& step = scene.transition;
    const RasterOrigin raster = gameplay_raster(scene.game, o);
    const double x = scene.game.camera_x - raster.x + step.centre_x, y = scene.game.camera_y - raster.y + step.centre_y;
    // How far a step is: the iris by its radius, the wipes by their count.
    const auto reach = [&](const Transition& s) { return s.kind == TransitionKind::Iris ? double(s.radius) : double(s.step); };
    double from = reach(step), to = from, part = 0;
    if (begins) {
        from = step.kind == TransitionKind::Iris ? std::hypot(std::max(x, w - x), std::max(y, kScreenHeight - y)) : 0;
        part = fade_fraction(t, shown, next_shown);
    } else if (same_transition(f, next)) {
        to = reach(next->transition);
        part = fraction(t, shown, next_shown);
    }
    const double now = from + (to - from) * part;
    switch (step.kind) {
    case TransitionKind::Iris:
        // A circle over the frozen world and the HUD; the sprites of the moment stay on top.
        out.iris = true;
        out.x = x;
        out.y = y;
        out.radius = now;
        return &scene;
    case TransitionKind::StaggeredBlocks: {
        // Ten of the original's 176 rows per step, from the top and from the bottom.
        const double rows = std::min(10 * now / kViewHeight, .5) * ph;
        out.bars = {Opening::Bar{0, 0, double(w), rows}, Opening::Bar{0, ph - rows, double(w), double(ph)}};
        return &scene;
    }
    case TransitionKind::ColumnReveal: {
        // One curtain that opens from the middle, one of ten columns to each side per step.
        const double side = std::max(0., 1 - now / kColumnRevealSteps) * w / 2;
        out.bars = {Opening::Bar{0, 0, side, double(ph)}, Opening::Bar{w - side, 0, double(w), double(ph)}};
        return &scene;
    }
    default: return nullptr;
    }
}

}  // namespace

Presenter::Presenter(const PresenterAssets& assets) : assets_(assets) {}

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
    history_.publish(scene, shown_at, view_time(scene, shown_at));
}

int Presenter::resolve_pack(const Scene& scene, RgbFrame& image, int at_least) {
    GameplayLayers& layer = layers_;
    const auto* pack = layer.pack.pack;
    if (!pack) {
        if (!enlarged_.empty()) std::vector<u32>().swap(enlarged_);
        return 1;
    }
    constexpr int backdrop = assets::kTileIdCount;
    std::array<const def::Image*, backdrop + 1> images{};
    std::array<bool, backdrop + 1> sampled{};
    const auto index_of = [&](int address) { return address < -1 ? backdrop : address / 256; };
    const bool samples = !layer.pack.samples.empty();
    int density = std::max(at_least, layer.pack.density);
    for (const int address : layer.addresses) {
        if (address == -1) continue;
        const int index = index_of(address);
        if (sampled[index]) continue;
        sampled[index] = true;
        const auto key = index == backdrop ? render::level_backdrop_key(layer.mapped_level) :
                                              render::level_tile_key(layer.mapped_level, index);
        const int width = index == backdrop ? kScreenWidth : 16;
        const int height = index == backdrop ? kScreenHeight : 16;
        const auto* art = pack->frame(key, width, height, {}, layer.pack.seconds, 0);
        images[index] = art;
        if (art) {
            density = std::max(density, art->width() / width);
        }
    }
    if (density == 1 && !samples && std::ranges::none_of(images, [](auto* art) { return art != nullptr; })) return 1;
    std::array<def::Color, 256> palette;
    std::ranges::transform(layer.colours, palette.begin(), [](u32 xrgb) {
        return def::Color{u8(xrgb >> 16), u8(xrgb >> 8), u8(xrgb)};
    });
    layer.light.update(scene, assets_for(scene), layer.colours);
    const int pitch = image.width * density, rows = image.height * density;
    if (density > 1) {
        enlarged_.resize(std::size_t(pitch) * rows);
        for (int y = 0; y < image.height; ++y) {
            u32* row = enlarged_.data() + y * density * pitch;
            for (int x = 0; x < image.width; ++x)
                std::fill_n(row + x * density, density, image.xrgb[y * image.width + x]);
            for (int dy = 1; dy < density; ++dy)
                std::copy_n(row, pitch, row + dy * pitch);
        }
        image.xrgb.swap(enlarged_);
    }

    // Consecutive texels from the same material can be placed as a strip.
    for (std::size_t offset = 0; offset < layer.addresses.size();) {
        const int address = layer.addresses[offset];
        const auto* art = address == -1 ? nullptr : images[index_of(address)];
        if (!art) {
            ++offset;
            continue;
        }
        const bool background = address < -1;
        const int width = background ? kScreenWidth : 16, height = background ? kScreenHeight : 16;
        const int texel = background ? -2 - address : address % 256;
        const int from_x = texel % width, from_y = texel / width;
        const int x = static_cast<int>(offset % image.width), y = static_cast<int>(offset / image.width);
        const int limit = std::min(width - from_x, image.width - x);
        const int step = background ? -1 : 1;
        int run = 1;
        while (run < limit && layer.addresses[offset + run] == address + step * run) ++run;
        composite_art(image.xrgb, pitch, rows,
                      {x * density, y * density, run * density, density,
                       width * density, height * density, from_x * density, from_y * density},
                      *art, palette, layer.light[ArtKind::Terrain]);
        offset += run;
    }
    if (samples) {
        for (std::size_t pixel = 0; pixel < layer.pack.heads.size(); ++pixel)
            if (layer.pack.heads[pixel] >= 0)
                layer.pack.composite(static_cast<int>(pixel), density, image.xrgb, pitch, rows, palette, layer.light);
    }
    image.width = pitch;
    image.height = rows;
    return density;
}

int Presenter::render(LogicalTime now, const PresenterSettings& in, RgbFrame& out, const def::ScenePack* pack, bool camera_debug) {
    PresenterSettings s = in;
    s.width = std::clamp(s.width & ~1, kScreenWidth, kMaxPresentWidth);
    debug_.gameplay = false;
    out.opening = {};
    out.kept.clear();
    layers_.mapped_level = -1;
    layers_.addresses.clear();
    layers_.pack.reset(0);
    layers_.pack.pack = pack;
    layers_.pack.seconds = pack ? now.seconds() : 0;

    const bool smooth = s.interpolation || s.smooth_effects;
    LogicalTime target = now;
    if (smooth && !s.run_ahead) target = now < kPresentationDelay ? LogicalTime{} : now - kPresentationDelay;
    const auto window = history_.select(now, target, smooth && s.run_ahead);
    if (!window) {
        black_frame(s.width, kScreenHeight, out);
        return 1;
    }
    const auto [at, available, t] = *window;
    const Scene& f = record(at).scene;

    if (f.kind == SceneKind::Gameplay && !f.blank && f.game.world_valid() && f.level < 16 &&
        (s.tile_levels & (1u << f.level)) && assets_for(f).level) {
        layers_.mapped_level = f.level;
        layers_.addresses.assign(std::size_t(s.width) * kScreenHeight, -1);
    }
    layers_.colours = fade_lut(f, nullptr, 0);
    if (!smooth && s.width == kScreenWidth && s.hud != HudLayout::None) {
        // The faithful picture, unchanged.
        render_faithful(f, assets_for(f), frame_, &layers_);
        if (camera_debug && f.kind == SceneKind::Gameplay && f.game.world_valid()) {
            const RasterOrigin raster = gameplay_raster(f.game, {});
            pose_.interpolated = debug_.camera_interpolated = false;
            pose_.alpha = 1;
            fill_debug(f, {}, raster, {raster.x, raster.x + kScreenWidth, raster.y, raster.y + kViewHeight});
        }
        out.width = frame_.width;
        out.height = frame_.height;
        out.xrgb.resize(frame_.pixels.size());
        to_xrgb(frame_, out.xrgb);
        out.pixel_aspect = pixel_aspect(frame_.width, frame_.height);
        return resolve_pack(f, out);
    }
    double map_fraction = 0;
    if (f.kind == SceneKind::Gameplay && assets_for(f).level)
        render_gameplay_view(at, available, t, s, out);
    else
        map_fraction = render_other(at, available, t, s, out);
    const int density = resolve_pack(f, out);
    if (map_fraction > 0) sample_map_scroll(out, map_fraction, density);
    if (out.opening.iris) render_kept(density, out);
    return density;
}

// What the iris leaves visible: its sprites over black, made like the picture it closes over, in the
// same camera, palette and density.
void Presenter::render_kept(int density, RgbFrame& out) {
    layers_.mapped_level = -1;
    layers_.addresses.clear();
    options_.transition = TransitionDraw::Kept;
    render_gameplay(*transition_, assets_for(*transition_), options_, frame_, &layers_);
    kept_.width = frame_.width;
    kept_.height = frame_.height;
    kept_.xrgb.resize(frame_.pixels.size());
    std::ranges::transform(frame_.pixels, kept_.xrgb.begin(), [&](u8 ink) { return layers_.colours[ink]; });
    if (transition_->game.world_valid()) cut_to_world(kept_);
    resolve_pack(*transition_, kept_, density);
    out.kept.swap(kept_.xrgb);
}

void Presenter::render_gameplay_view(std::size_t at, std::size_t available, LogicalTime t, const PresenterSettings& s, RgbFrame& out) {
    const Record& r = record(at);
    const Scene& f = r.scene;
    const Record* next = at + 1 < available ? &record(at + 1) : nullptr;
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
    visible_ = {};
    GameplayRenderOptions& o = options_;
    o = {};
    o.width = w;
    o.backdrop = s.backdrop;
    o.hud = s.hud;
    bool lerp = false;   // the camera is interpolated between the two views
    if (world) {
        const double sw = std::max<int>(view->game.view_width, kViewWidth);
        const PresentWindow window = present_window(*view, pose_.x - (w - sw) / 2.0, pose_.y, w, ph);
        visible_ = window.visible;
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

    // At the instant of a step the published picture itself is shown, as with every other motion.
    if (s.smooth_effects && !f.blank && t > r.shown_at) {
        transition_ = open_transition(f, r.shown_at, next ? &next->scene : nullptr, next ? next->shown_at : r.shown_at, t, w, ph, o, out.opening);
        if (transition_) o.transition = TransitionDraw::Open;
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
        layers_.colours = lut;
        for (std::size_t i = 0; i < frame_.pixels.size() && i < out.xrgb.size(); ++i) out.xrgb[i] = lut[frame_.pixels[i]];
    } else {
        to_xrgb(frame_, out.xrgb);
    }
    if (!world) return;
    const RasterOrigin raster = gameplay_raster(view->game, o);
    fill_debug(*view, o, raster, visible_);
    debug_.camera_interpolated = lerp;
    if (!f.blank) cut_to_world(out);
}

// Outside the region's visible world: literal black, not DAC entry 0. The world pixel of a
// picture pixel is the tile raster's (the same integer camera as the renderer's).
void Presenter::cut_to_world(RgbFrame& out) {
    const int w = out.width, ph = options_.hud == HudLayout::None ? kScreenHeight : kViewHeight;
    const int raster_x = raster_camera(options_.camera_x), raster_y = raster_camera(options_.camera_y);
    const int left = std::clamp(visible_.x0 - raster_x, 0, w);
    const int right = std::clamp(visible_.x1 - raster_x, left, w);
    for (int y = 0; y < ph; ++y) {
        u32* row = out.xrgb.data() + y * w;
        const bool clipped = raster_y + y < visible_.y0 || raster_y + y >= visible_.y1;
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
    if (!s.smooth_effects || !next) return false;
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

// Scroll scenes fill the selected width. Other screens retain their authored aspect.
double Presenter::render_other(std::size_t at, std::size_t available, LogicalTime t, const PresenterSettings& s, RgbFrame& out) {
    const Record& r = record(at);
    const Scene& f = r.scene;
    const Record* next = at + 1 < available ? &record(at + 1) : nullptr;
    const double step_t = next ? fraction(t, r.shown_at, next->shown_at) : 0;
    const bool same_scroll = s.smooth_effects && next && step_t > 0 && same_transition(f, &next->scene) &&
        f.kind == SceneKind::Screen && f.screen.kind == ScreenKind::Scroll &&
        next->scene.screen.kind == ScreenKind::Scroll && f.transition.kind == TransitionKind::MapScroll &&
        f.screen.scroll.screen == next->scene.screen.scroll.screen;
    const ScrollView& view = f.screen.scroll;
    const bool map = f.kind == SceneKind::Screen && f.screen.kind == ScreenKind::Scroll && view.screen == ScrollScreen::WorldMap;
    double offset = 0;
    if (map && same_scroll && !f.blank) {
        const ScrollView& to = next->scene.screen.scroll;
        const double delta = static_cast<double>(to.x) - view.x;
        const int columns = s.width == kScreenWidth ? kClassicScrollWidth : s.width;
        if (std::abs(delta) < columns && view.marker_frame == to.marker_frame &&
            view.marker_x == to.marker_x && view.marker_y == to.marker_y)
            offset = delta * step_t;
    }
    const int whole = static_cast<int>(std::floor(offset));
    const double subpixel = offset - whole;
    const auto assets = assets_for(f);
    const bool scroll = render_scroll(f, assets, s.width, ScrollLayers::All, frame_, &layers_.pack, whole, subpixel > 0);
    if (!scroll) render_screen(f, assets, frame_, &layers_.pack, s.hud != HudLayout::None);
    const int ow = std::max(s.width, frame_.width), oh = frame_.height, ox = (ow - frame_.width) / 2;
    out.width = ow;
    out.height = oh;
    out.pixel_aspect = pixel_aspect(frame_.width - (scroll && subpixel > 0), frame_.height);
    out.xrgb.assign(static_cast<std::size_t>(ow) * oh, kBlack);
    if (frame_.blank) return 0;

    std::array<u32, 256> lut;
    if (!fade_lut_at(at, available, t, s, lut)) lut = fade_lut(f, nullptr, 0);
    layers_.colours = lut;
    if (!layers_.pack.heads.empty() && ow != frame_.width) {
        std::vector<int> centered(std::size_t(ow) * oh, -1);
        for (int y = 0; y < oh; ++y)
            std::copy_n(layers_.pack.heads.data() + y * frame_.width, frame_.width, centered.data() + y * ow + ox);
        layers_.pack.heads.swap(centered);
    }
    for (int y = 0; y < frame_.height; ++y)
        for (int x = 0; x < frame_.width; ++x)
            out.xrgb[static_cast<std::size_t>(y) * ow + x + ox] = lut[frame_.at(x, y)];

    if (map) return scroll ? subpixel : 0;
    if (scroll && same_scroll &&
        render_scroll(next->scene, assets_for(next->scene), s.width, ScrollLayers::Background, next_frame_) &&
        render_scroll(f, assets, s.width, ScrollLayers::Background, layer_)) {
        // The captions stay in place over the moving motif, including when a pack supplies them.
        const int shift_x = next->scene.screen.scroll.x - view.x;
        const int shift_y = next->scene.screen.scroll.y - view.y;
        const int width = s.width == kScreenWidth ? kClassicScrollWidth : s.width;
        if (scroll_motif(layer_, next_frame_, shift_x, shift_y, step_t, width, lut, out)) {
            for (int y = 0; y < frame_.height; ++y)
                for (int x = 0; x < width; ++x)
                    if (const u8 c = frame_.at(x, y); (c & kCaptionColours) != 0)
                        out.xrgb[static_cast<std::size_t>(y) * ow + x] = lut[c];
        }
    }
    return 0;
}

}  // namespace pre2::render
