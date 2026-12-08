// Prehistorik 2 Definitive: the program.
//
// Bring-up stage: opens the window, shows generated test content, plays a test tone and prints
// key events. The real game (runtime::Game over the asset store) replaces TestContent through
// the LoopHooks in app_loop.hpp.

#include <cmath>
#include <cstdio>
#include <exception>
#include <string>

#include "platform/app_log.hpp"
#include "platform/entry.hpp"
#include "platform/platform.hpp"
#include "platform/user_folders.hpp"
#include "shell/app_loop.hpp"
#include "shell/options.hpp"
#include "shell/test_content.hpp"

using namespace pre2;

namespace {

int fail_check(const char* what, const std::string& detail = {}) {
    std::fprintf(stderr, "platform-selftest FAILED: %s%s%s\n", what, detail.empty() ? "" : ": ", detail.c_str());
    return 1;
}

bool same_rect(platform::PixelRect r, int x, int y, int w, int h) {
    return r.x == x && r.y == y && r.w == w && r.h == h;
}

// Headless check of the platform layer: SDL's dummy drivers, the input paths with synthetic
// events, the layout maths, and ~120 frames of the real loop.
int platform_selftest() {
    platform::PlatformConfig cfg;
    cfg.video_driver = "dummy";
    cfg.audio_driver = "dummy";
    cfg.window_width = 640;
    cfg.window_height = 480;
    platform::Platform p(cfg);

    std::string why;
    if (!p.self_test_input(why)) return fail_check("input", why);

    // Layout: the 320x200 4:3 picture fills a 4:3 window, is letterboxed in a wide one, and
    // integer scaling picks a whole vertical factor.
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

    shell::TestContent content;
    shell::LoopHooks hooks;
    hooks.key = [&](const KeyEvent& k) { content.on_key(k, false); };
    hooks.advance = [&](LogicalDuration dt) { content.advance(dt); };
    hooks.frame = [&] { return content.frame(); };
    hooks.fill_audio = [&](platform::AudioOutput& a) { content.fill_audio(a); };

    const i64 t0 = p.now_ns();
    const shell::LoopResult r = shell::run(p, hooks, 120);
    const i64 t1 = p.now_ns();
    if (t1 < t0) return fail_check("clock went backwards");
    if (r.frames != 120 || p.frames_presented() != 120) return fail_check("frame count", std::to_string(r.frames));

    // Decoupled pacing: logical frames follow the elapsed (logical) time, not the frame count.
    const double expected = r.advanced.seconds() / content.period().seconds();
    if (std::fabs(static_cast<double>(content.logical_frames()) - expected) > 1.0) {
        return fail_check("logical frames", std::to_string(content.logical_frames()) + " vs " + std::to_string(expected));
    }
    if (p.audio().available() && content.audio_blocks() == 0) return fail_check("no audio queued");

    std::printf("platform-selftest ok: %u frames in %.2f s, %u logical frames (%.4f Hz), audio %s",
                r.frames, static_cast<double>(t1 - t0) * 1e-9, content.logical_frames(),
                1.0 / content.period().seconds(), p.audio().available() ? "on" : "unavailable");
    if (p.audio().available()) std::printf(" (%d Hz, %d ch)", p.audio().sample_rate(), p.audio().channels());
    std::printf("\n");
    return 0;
}

int run_program(const shell::Options& o) {
    platform::PlatformConfig cfg;
    cfg.title = "Prehistorik 2";
    cfg.window_width = 960;
    cfg.window_height = 720;   // 4:3
    cfg.fullscreen = o.fullscreen;
    cfg.integer_scaling = o.integer_scaling;
    cfg.filter = o.linear ? platform::Filter::Linear : platform::Filter::Nearest;
    cfg.vsync = !o.no_vsync;
    cfg.audio = !o.no_audio;
    platform::Platform p(cfg);

    shell::TestContent content;
    shell::LoopHooks hooks;
    hooks.key = [&](const KeyEvent& k) { content.on_key(k, true); };
    hooks.advance = [&](LogicalDuration dt) { content.advance(dt); };
    hooks.frame = [&] { return content.frame(); };
    hooks.fill_audio = [&](platform::AudioOutput& a) { content.fill_audio(a); };
    hooks.window = [&](const platform::WindowEvent& w) {
        if (w.kind == platform::WindowEvent::Kind::Resized) std::printf("window %dx%d\n", w.width, w.height);
    };
    const shell::LoopResult r = shell::run(p, hooks, static_cast<unsigned>(o.frames > 0 ? o.frames : 0));
    std::printf("done: %u frames presented, %u logical frames, vsync %s\n", r.frames, content.logical_frames(),
                p.vsync_active() ? "on" : "off");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    const shell::Options options = shell::parse_options(argc, argv);
    if (!options.error.empty() || options.help) {
        std::fprintf(options.error.empty() ? stdout : stderr, "%s%s", options.error.empty() ? "" : (options.error + "\n").c_str(),
                     shell::usage());
        return options.error.empty() ? 0 : 2;
    }
    platform::AppLog log(platform::connect_terminal());
    try {
        if (options.selftest) return platform_selftest();
        log.open(platform::pref_path());
        return run_program(options);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        if (!options.selftest) platform::show_fatal_error(log, e.what());
        return 1;
    }
}
