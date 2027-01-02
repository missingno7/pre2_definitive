#include "shell/selftest.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "app/display_layout.hpp"
#include "game/scene.hpp"
#include "platform/messages.hpp"
#include "render/lay_opening.hpp"
#include "render/regions.hpp"
#include "shell/app_loop.hpp"
#include "shell/notice.hpp"

namespace pre2::shell {

// ---- the platform self-test (no game data needed) ---------------------------------------------

#ifdef PRE2_CLIENT_PROBE
static int fail_check(const char* what, const std::string& detail = {}) {
    platform::print_err("platform-selftest FAILED: %s%s%s\n", what, detail.empty() ? "" : ": ", detail.c_str());
    return 1;
}

static bool same_rect(platform::PixelRect r, int x, int y, int w, int h) {
    return r.x == x && r.y == y && r.w == w && r.h == h;
}

// Headless check of the platform layer: SDL's dummy drivers, the input paths with synthetic
// events, the layout maths, and 120 frames of the real loop with a test picture and silence.
int platform_selftest() {
    platform::PlatformConfig cfg;
    cfg.video_driver = "dummy";
    cfg.audio_driver = "dummy";
    cfg.window_width = 640;
    cfg.window_height = 480;
    platform::Platform p(cfg);

    std::string why;
    if (!p.self_test_input(why)) return fail_check("input", why);

    using platform::fit_frame;
    const double pa = platform::kPixelAspect320x200On4x3;
    if (!same_rect(fit_frame(1280, 960, 320, 200, pa, false), 0, 0, 1280, 960)) return fail_check("fit 4:3");
    if (!same_rect(fit_frame(1920, 1080, 320, 200, pa, false), 240, 0, 1440, 1080)) return fail_check("fit wide");
    if (!same_rect(fit_frame(1920, 1080, 320, 200, pa, true), 293, 40, 1333, 1000)) {
        const auto r = fit_frame(1920, 1080, 320, 200, pa, true);
        return fail_check("fit integer", std::to_string(r.x) + "," + std::to_string(r.y) + "," +
                                             std::to_string(r.w) + "," + std::to_string(r.h));
    }
    if (!same_rect(fit_frame(800, 800, 640, 400, 1.0, false), 0, 150, 800, 500)) return fail_check("fit square");
    if (!same_rect(fit_frame(1920, 1080, 320, 200, pa, def::FrameScale::stretch), 0, 0, 1920, 1080))
        return fail_check("stretch ignores pixel aspect");

    if (p.software_renderer()) {
        // Six source texels cover five output pixels. A half-texel tie
        // selects different stripes with fixed and floating point steps.
        std::vector<u32> stripes(768 * 576 + 1);
        for (int y = 0; y < 576; ++y)
            for (int x = 0; x < 768; ++x)
                stripes[y * 768 + x] = static_cast<u32>((x % 16) * 0x110000 + (y % 16) * 0x11);
        const platform::VideoFrame hd{{768, 576, stripes, 1.0, 4}};
        std::vector<u32> actual;
        int w = 0, h = 0;
        if (!p.present_and_read(hd, nullptr, actual, w, h)) return fail_check("HD readback");
        const auto expected = compose_window(w, h, hd, {}, cfg.frame_scale, cfg.filter, true);
        if (actual.size() != expected.size()) return fail_check("HD output dimensions");
        for (std::size_t i = 0; i < actual.size(); ++i)
            if ((actual[i] ^ expected[i]) & 0xFFFFFFu) return fail_check("HD nearest sampling", std::to_string(i));
    }

    std::vector<u32> picture(320 * 200);
    for (std::size_t i = 0; i < picture.size(); ++i) picture[i] = static_cast<u32>((i % 320) * 255 / 319) * 0x010101u;
    std::vector<float> silence;
    shell::LoopHooks hooks;
    hooks.frame = [&] { return platform::VideoFrame{{320, 200, picture, pa}}; };
    hooks.fill_audio = [&](platform::AudioOutput& a) {
        if (!a.available() || a.queued_ns() > 50'000'000) return;
        silence.assign(static_cast<std::size_t>(a.sample_rate() / 100 * a.channels()), 0.0f);
        a.queue(std::span<const float>(silence));
    };
    // The notice of a console without game files: drawn, and any button ends it.
    if (shell::show_notice(p, "No game data folder found.\n  a line that is much too long for the window and goes on in the next one, wherever it ends", 3) != 3)
        return fail_check("notice");
    const u64 shown = p.frames_presented();

    const i64 t0 = p.now_ns();
    const shell::LoopResult r = shell::run(p, hooks, 120);
    const i64 t1 = p.now_ns();
    if (t1 < t0) return fail_check("clock went backwards");
    if (r.frames != 120 || p.frames_presented() != shown + 120) return fail_check("frame count", std::to_string(r.frames));
    if (r.advanced <= LogicalDuration{}) return fail_check("no time advanced");

    platform::print_out("platform-selftest ok: %u frames in %.2f s, audio %s", r.frames, static_cast<double>(t1 - t0) * 1e-9,
                p.audio().available() ? "on" : "unavailable");
    if (p.audio().available()) platform::print_out(" (%d Hz, %d ch)", p.audio().sample_rate(), p.audio().channels());
    platform::print_out("\n");
    return 0;
}

void Script::step(app::Host& h, int window_w, int window_h) {
    app::GameSession& s = h.session();
    const double t = s.game().now().seconds();
    const bool playing = s.game().scene().kind == SceneKind::Gameplay && s.game().state().input_log.demo_playback == 0;
    if (touch_) return touch_step(h, t, playing, static_cast<float>(window_w), static_cast<float>(window_h));
    if (tap_ != Key::None && t >= release_at_) {
        h.key(tap_, false);
        tap_ = Key::None;
    }
    if (playing != right_) {
        h.key(Key::Right, playing);
        right_ = playing;
    }
    if (tap_ == Key::None && t >= next_tap_) {
        if (playing) tap_ = (++count_ % 2) ? Key::Up : Key::Space;
        else tap_ = (++count_ % 2) ? Key::Space : Key::Enter;
        h.key(tap_, true);
        release_at_ = t + 0.15;
        next_tap_ = t + (playing ? 0.6 : 1.0);
        ++taps_;
    }
}

void Script::finger(app::Host& h, app::PointerInput::Phase phase, u64 id, float x, float y) {
    app::PointerInput p;
    p.phase = phase;
    p.id = id;
    p.x = x;
    p.y = y;
    h.pointer(p);
}

void Script::touch_step(app::Host& h, double t, bool playing, float w, float hgt) {
    using Phase = app::PointerInput::Phase;
    const app::TouchLayout l = h.touch_controls().layout();
    if (tap_down_ && t >= release_at_) {
        finger(h, Phase::up, kTap, tap_x_, tap_y_);
        tap_down_ = false;
    }
    // The stick: planted at the left and pushed right while a live game runs.
    if (playing != right_) {
        const float x = 0.2f * w, y = 0.7f * hgt;
        if (playing) {
            finger(h, Phase::down, kStick, x, y);
            finger(h, Phase::move, kStick, x + l.stick.r, y);
        } else {
            finger(h, Phase::up, kStick, x + l.stick.r, y);
        }
        right_ = playing;
    }
    if (!tap_down_ && t >= next_tap_) {
        if (playing) {
            const bool jump = ++count_ % 2;
            const app::TouchCircle& b = l.button(jump ? app::TouchButton::Jump : app::TouchButton::Bash);
            tap_x_ = b.x;
            tap_y_ = b.y;
        } else {
            tap_x_ = 0.6f * w;
            tap_y_ = 0.5f * hgt;
        }
        finger(h, Phase::down, kTap, tap_x_, tap_y_);
        tap_down_ = true;
        release_at_ = t + 0.15;
        next_tap_ = t + (playing ? 0.6 : 1.0);
        ++taps_;
    }
}

#endif
void BlackWatch::look(const Scene& scene, const app::FrameView& f, LogicalTime now, bool paused) {
    const bool level_picture = !paused && scene.kind == SceneKind::Gameplay && scene.game.surface == Surface::World && !scene.blank &&
                               scene.transition.kind == TransitionKind::None && f.width > 0 && f.height > 0;
    if (!level_picture || !black(f)) {
        since_set_ = false;
        reported_ = false;
        return;
    }
    if (!since_set_) {
        since_ = now;
        since_set_ = true;
    }
    if (reported_ || now - since_ < LogicalDuration::from_ns(1'000'000'000)) return;
    reported_ = true;
    const GameplayScene& g = scene.game;
    const render::PresentWindow w = render::present_window(scene, g.camera_x - (f.width - 320) / 2.0, g.camera_y, f.width, kViewHeight);
    int lit = 0;
    for (const assets::Rgb6& c : scene.palette) lit += (c.r | c.g | c.b) != 0;
    platform::print_err("diagnostic: the play field has been black for a second at %.3f s: level %u, camera %d,%d, view width %d, "
                        "room %d, level flags %u, %u sprites, %d palette entries lit; picture %dx%d, region %u bounds x %d..%d "
                        "y %d..%d, window at %.1f,%.1f, visible x %d..%d y %d..%d\n",
                        now.seconds(), static_cast<unsigned>(scene.level), g.camera_x, g.camera_y, static_cast<int>(g.view_width),
                        g.room ? 1 : 0, static_cast<unsigned>(g.level_flags.bits), static_cast<unsigned>(g.sprites.size()), lit, f.width, f.height,
                        static_cast<unsigned>(w.region.id), w.region.bounds.x0, w.region.bounds.x1, w.region.bounds.y0,
                        w.region.bounds.y1, w.x, w.y, w.visible.x0, w.visible.x1, w.visible.y0, w.visible.y1);
}

bool BlackWatch::black(const app::FrameView& f) {
    const int rows = std::min(f.height, kViewHeight);
    for (int y = 0; y < rows; y += 4)
        for (int x = 0; x < f.width; x += 4)
            if ((f.xrgb[static_cast<std::size_t>(y) * static_cast<std::size_t>(f.width) + static_cast<std::size_t>(x)] & 0x00FFFFFFu) != 0) return false;
    return true;
}

#ifdef PRE2_CLIENT_PROBE
const char* scene_name(const Scene& s) {
    switch (s.kind) {
    case SceneKind::None: return "none";
    case SceneKind::Gameplay: return "gameplay";
    case SceneKind::Screen: return "screen";
    }
    return "?";
}

std::vector<u32> flat_picture(const platform::VideoFrame& f) {
    std::vector<u32> out(f.xrgb.begin(), f.xrgb.end());
    render::lay_opening(out, f.width, f.height, double(f.width) / f.density, double(f.height) / f.density, f.opening, f.kept);
    return out;
}

// The window as the player sees it: the picture letterboxed as present() places it, the UI
// layer stretched over it. For --selftest-window-shot.
std::vector<u32> compose_window(int ww, int wh, const platform::VideoFrame& f, const platform::UiLayer& ui, def::FrameScale frame_scale, def::Filter filter, bool software) {
    std::vector<u32> out(static_cast<std::size_t>(ww) * static_cast<std::size_t>(wh), 0xFF000000u);
    const platform::PixelRect r = platform::fit_frame(ww, wh, f.width / f.density, f.height / f.density, f.pixel_aspect, frame_scale);
    auto mode = def::scaler(filter);
    if (f.density > 1) mode = {"HD", 1, mode.sampling};
    std::vector<def::Color> source(static_cast<std::size_t>(f.width) * f.height), scratch;
    const auto visible = f.xrgb.first(source.size());
    std::transform(visible.begin(), visible.end(), source.begin(), [](u32 c) {
        return def::Color{u8(c >> 16), u8(c >> 8), u8(c), 255};
    });
    const auto pixels = def::prepare(mode, f.width, f.height, source, scratch);
    const int w = f.width * mode.factor, h = f.height * mode.factor;
    auto read = [&](int x, int y) { return pixels[std::clamp(y, 0, h - 1) * w + std::clamp(x, 0, w - 1)]; };
    // SDL software nearest uses a truncated 16.16 step on both axes.
    // Model it only for readback. Keep logical captures backend-independent.
    const auto nearest = [software](int i, int src, int dst, double centre) {
        if (!software) return int(centre);
        const auto step = (static_cast<i64>(src) << 16) / dst;
        return static_cast<int>((step / 2 + i * step) >> 16);
    };
    for (int y = 0; y < r.h; ++y) {
        const double sy = (y + 0.5) * h / r.h;
        for (int x = 0; x < r.w; ++x) {
            const double sx = (x + 0.5) * w / r.w;
            auto pixel = read(nearest(x, w, r.w, sx), nearest(y, h, r.h, sy));
            if (mode.sampling == def::Sampling::linear) {
                const int ix = int(std::floor(sx - 0.5)), iy = int(std::floor(sy - 0.5));
                auto component = [&](u8 def::Color::*channel) {
                    const double a = sx - 0.5 - ix, b = sy - 0.5 - iy;
                    auto row = [&](int j) { return (1 - a) * read(ix, j).*channel + a * read(ix + 1, j).*channel; };
                    return u8(std::lround((1 - b) * row(iy) + b * row(iy + 1)));
                };
                pixel = {component(&def::Color::r), component(&def::Color::g), component(&def::Color::b), 255};
            }
            out[(r.y + y) * ww + r.x + x] = 0xFF000000u | (u32(pixel.r) << 16) | (u32(pixel.g) << 8) | pixel.b;
        }
    }
    if (f.opening != Opening{}) {
        const auto cut = [&](const std::vector<u32>& window) {
            std::vector<u32> picture;
            for (int y = r.y; y < r.y + r.h; ++y) picture.insert(picture.end(), &window[std::size_t(y) * ww + r.x], &window[std::size_t(y) * ww + r.x] + r.w);
            return picture;
        };
        auto picture = cut(out);
        std::vector<u32> kept;
        if (!f.kept.empty()) {
            auto hero = f;
            hero.xrgb = f.kept;
            hero.opening = {};
            kept = cut(compose_window(ww, wh, hero, {}, frame_scale, filter, software));
        }
        render::lay_opening(picture, r.w, r.h, double(f.width) / f.density, double(f.height) / f.density, f.opening, kept);
        for (int y = 0; y < r.h; ++y) std::copy_n(&picture[std::size_t(y) * r.w], r.w, &out[std::size_t(r.y + y) * ww + r.x]);
    }
    if (ui.width <= 0 || (ui.argb.empty() && ui.drawing.empty())) return out;
#ifdef PRE2_TTF
    if (!ui.drawing.empty()) {
        platform::paint_ui(out, ww, wh, ui);
        return out;
    }
#endif
    for (int y = 0; y < wh; ++y) {
        const int sy = (2 * y + 1) * ui.height / (2 * wh);
        for (int x = 0; x < ww; ++x) {
            const u32 c = ui.argb[static_cast<std::size_t>(sy) * static_cast<std::size_t>(ui.width) + static_cast<std::size_t>((2 * x + 1) * ui.width / (2 * ww))];
            const u32 a = c >> 24;
            if (a == 0) continue;
            u32& d = out[static_cast<std::size_t>(y) * static_cast<std::size_t>(ww) + static_cast<std::size_t>(x)];
            const auto mix = [&](int sh) { return ((((c >> sh) & 0xFF) * a + ((d >> sh) & 0xFF) * (255 - a)) / 255) << sh; };
            d = 0xFF000000u | mix(16) | mix(8) | mix(0);
        }
    }
    return out;
}

#endif
}  // namespace pre2::shell
