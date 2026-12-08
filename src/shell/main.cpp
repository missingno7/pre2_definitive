// Prehistorik 2 Definitive: the program.
//
// Finds the game files, starts the platform (window, audio, input) and runs app::GameSession
// in the main loop of app_loop.hpp: wall-clock time measured here becomes logical time, keys go
// straight to the game, the newest picture is presented at the display's pace and the game's
// audio is queued to the device.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "app/game_session.hpp"
#include "assets/error.hpp"
#include "core/trap.hpp"
#include "game/scene.hpp"
#include "platform/app_log.hpp"
#include "platform/entry.hpp"
#include "platform/platform.hpp"
#include "platform/user_folders.hpp"
#include "pre2_build_info.hpp"
#include "shell/app_loop.hpp"
#include "shell/options.hpp"
#include "shell/png.hpp"

using namespace pre2;

namespace {

constexpr int kExitError = 1;
constexpr int kExitUsage = 2;
constexpr int kExitGameData = 3;
constexpr int kExitTrap = 4;

// ---- the platform self-test (no game data needed) ---------------------------------------------

int fail_check(const char* what, const std::string& detail = {}) {
    std::fprintf(stderr, "platform-selftest FAILED: %s%s%s\n", what, detail.empty() ? "" : ": ", detail.c_str());
    return 1;
}

bool same_rect(platform::PixelRect r, int x, int y, int w, int h) {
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

    std::vector<u32> picture(320 * 200);
    for (std::size_t i = 0; i < picture.size(); ++i) picture[i] = static_cast<u32>((i % 320) * 255 / 319) * 0x010101u;
    std::vector<float> silence;
    shell::LoopHooks hooks;
    hooks.frame = [&] { return platform::VideoFrame{320, 200, picture, pa}; };
    hooks.fill_audio = [&](platform::AudioOutput& a) {
        if (!a.available() || a.queued_ns() > 50'000'000) return;
        silence.assign(static_cast<std::size_t>(a.sample_rate() / 100 * a.channels()), 0.0f);
        a.queue(std::span<const float>(silence));
    };
    const i64 t0 = p.now_ns();
    const shell::LoopResult r = shell::run(p, hooks, 120);
    const i64 t1 = p.now_ns();
    if (t1 < t0) return fail_check("clock went backwards");
    if (r.frames != 120 || p.frames_presented() != 120) return fail_check("frame count", std::to_string(r.frames));
    if (r.advanced <= LogicalDuration{}) return fail_check("no time advanced");

    std::printf("platform-selftest ok: %u frames in %.2f s, audio %s", r.frames, static_cast<double>(t1 - t0) * 1e-9,
                p.audio().available() ? "on" : "unavailable");
    if (p.audio().available()) std::printf(" (%d Hz, %d ch)", p.audio().sample_rate(), p.audio().channels());
    std::printf("\n");
    return 0;
}

// ---- game data ----------------------------------------------------------------------------------

struct DataFolder {
    std::filesystem::path dir;                   // empty: none found
    std::vector<std::filesystem::path> searched;
};

// --data, then PRE2_GAME_DATA (either is taken as given), then the first existing folder of
// <exe folder>/gamedata, <user data folder>/gamedata, <external storage>/gamedata.
DataFolder find_game_data(const shell::Options& o) {
    DataFolder r;
    if (!o.data.empty()) {
        r.dir = o.data;
        r.searched.push_back(r.dir);
        return r;
    }
    if (const char* env = std::getenv("PRE2_GAME_DATA"); env != nullptr && *env != '\0') {
        r.dir = env;
        r.searched.push_back(r.dir);
        return r;
    }
    for (const std::filesystem::path& base : {platform::base_path(), platform::pref_path(), platform::external_storage_path()}) {
        if (base.empty()) continue;
        const std::filesystem::path p = base / "gamedata";
        r.searched.push_back(p);
        std::error_code ec;
        if (std::filesystem::is_directory(p, ec)) {
            r.dir = p;
            return r;
        }
    }
    return r;
}

// ---- the scripted self-test --------------------------------------------------------------------

// Keys for --selftest, decided on logical time and on what the game shows: taps Space and
// Enter (alternately, once a second) through the start-up screens, the front end and the mode
// screen; in a live game holds Right and taps Up (jump) and Space (fire) in turn.
class Script {
public:
    void step(app::GameSession& s) {
        const double t = s.game().now().seconds();
        if (tap_ != Key::None && t >= release_at_) {
            s.key(tap_, false);
            tap_ = Key::None;
        }
        const Scene& scene = s.game().scene();
        const bool playing = scene.kind == SceneKind::Gameplay && s.game().state().input_log.demo_playback == 0;
        if (playing != right_) {
            s.key(Key::Right, playing);
            right_ = playing;
        }
        if (tap_ == Key::None && t >= next_tap_) {
            if (playing) tap_ = (++count_ % 2) ? Key::Up : Key::Space;
            else tap_ = (++count_ % 2) ? Key::Space : Key::Enter;
            s.key(tap_, true);
            release_at_ = t + 0.15;
            next_tap_ = t + (playing ? 0.6 : 1.0);
            ++taps_;
        }
    }
    unsigned taps() const { return taps_; }

private:
    Key tap_ = Key::None;
    double release_at_ = 0.0, next_tap_ = 1.0;
    bool right_ = false;
    unsigned count_ = 0, taps_ = 0;
};

const char* scene_name(const Scene& s) {
    switch (s.kind) {
    case SceneKind::None: return "none";
    case SceneKind::Gameplay: return "gameplay";
    case SceneKind::Screen: return "screen";
    }
    return "?";
}

// ---- the program --------------------------------------------------------------------------------

int run_program(const shell::Options& o, const platform::AppLog& log) {
    const DataFolder data = find_game_data(o);
    if (data.dir.empty()) {
        std::string msg = "Prehistorik 2: no game data folder found. Searched:\n";
        for (const auto& p : data.searched) msg += "  " + p.string() + "\n";
        msg += "Copy the original game files there, or use --data DIR or the environment variable PRE2_GAME_DATA.";
        std::fprintf(stderr, "%s\n", msg.c_str());
        std::fflush(stderr);
        if (o.selftest_seconds <= 0.0 && !log.terminal()) platform::show_fatal_error(log, msg);
        return kExitGameData;
    }

    platform::PlatformConfig cfg;
    cfg.title = "Prehistorik 2";
    cfg.window_width = 960;
    cfg.window_height = 720;   // 4:3
    cfg.fullscreen = o.fullscreen;
    cfg.integer_scaling = o.integer_scaling;
    cfg.filter = o.linear ? platform::Filter::Linear : platform::Filter::Nearest;
    cfg.vsync = !o.no_vsync;
    cfg.audio = !o.no_audio;
    cfg.f11_fullscreen = !o.f11_fire;

    // Game data first: a missing or invalid file is reported before any window opens.
    app::SessionOptions so;
    if (o.level >= 0) so.direct_start = Game::DirectStart{static_cast<u8>(o.level), o.expert};
    std::unique_ptr<app::GameSession> session;
    try {
        session = std::make_unique<app::GameSession>(data.dir, GameConfig{}, so);
    } catch (const assets::AssetError& e) {
        const std::string msg = std::string("Prehistorik 2: the game data is missing or invalid.\n  ") + e.what() +
                                "\n  folder searched: " + data.dir.string() +
                                "\nCopy the original game files there, or use --data DIR or PRE2_GAME_DATA.";
        std::fprintf(stderr, "%s\n", msg.c_str());
        std::fflush(stderr);
        if (o.selftest_seconds <= 0.0 && !log.terminal()) platform::show_fatal_error(log, msg);
        return kExitGameData;
    } catch (const UnreachableQuirk& e) {
        std::fprintf(stderr, "simulation trap (UnreachableQuirk) at start-up: %s\n", e.what());
        std::fflush(stderr);
        return kExitTrap;
    }
    std::printf("game data: %s\n", data.dir.string().c_str());

    auto p = std::make_unique<platform::Platform>(cfg);
    session->open_audio(p->audio().available() ? static_cast<u32>(p->audio().sample_rate()) : 0, p->audio().channels());
    std::printf("audio: %s", p->audio().available() ? "on" : (o.no_audio ? "off (--no-audio)" : "unavailable"));
    if (p->audio().available()) std::printf(" (%d Hz, %d ch, target queue %.0f ms)", p->audio().sample_rate(), p->audio().channels(), so.audio_target_ms);
    std::printf("\n");

    const bool selftest = o.selftest_seconds > 0.0;
    const LogicalDuration selftest_end = LogicalDuration::from_ns(static_cast<i64>(o.selftest_seconds * 1e9));
    Script script;
    std::vector<float> audio_buf;
    // Queue depth (frames, before each push) per 10 s window of logical time, for the report.
    struct Window { std::size_t min = ~std::size_t{0}, max = 0; u64 underruns = 0; int trim_min = 0, trim_max = 0; };
    std::vector<Window> windows;
    platform::VideoFrame last_presented;

    shell::LoopHooks hooks;
    hooks.key = [&](const KeyEvent& k) { session->key(k.key, k.down); };
    hooks.advance = [&](LogicalDuration dt) {
        if (selftest) script.step(*session);
        session->advance(dt);
    };
    hooks.frame = [&] {
        const app::FrameView& f = session->frame();
        last_presented = platform::VideoFrame{f.width, f.height, f.xrgb, f.pixel_aspect};
        return last_presented;
    };
    hooks.fill_audio = [&](platform::AudioOutput& a) {
        if (!a.available()) return;
        const std::size_t queued = a.queued_frames();
        const u64 underruns_before = session->audio() ? session->audio()->stats().underruns : 0;
        bool clear = false;
        session->pump_audio(queued, audio_buf, clear);
        if (clear) {
            std::printf("audio: queue beyond one second dropped at %.3f s\n", session->game().now().seconds());
            a.clear();
        }
        if (!audio_buf.empty()) a.queue(std::span<const float>(audio_buf));
        if (const app::AudioPipe* pipe = session->audio(); pipe != nullptr && pipe->stats().pumps_measured > 0 && !audio_buf.empty()) {
            const auto w = static_cast<std::size_t>(session->game().now().sec / 10);
            if (windows.size() <= w) windows.resize(w + 1);
            Window& win = windows[w];
            win.min = std::min(win.min, queued);
            win.max = std::max(win.max, queued);
            win.underruns += pipe->stats().underruns - underruns_before;
            win.trim_min = std::min(win.trim_min, pipe->stats().trim);
            win.trim_max = std::max(win.trim_max, pipe->stats().trim);
        }
    };
    hooks.done = [&] {
        if (session->quit_requested()) return true;
        return selftest && session->game().now() >= selftest_end;
    };

    const i64 wall0 = p->now_ns();
    shell::LoopResult r;
    try {
        r = shell::run(*p, hooks, static_cast<unsigned>(o.frames > 0 ? o.frames : 0));
    } catch (const UnreachableQuirk& e) {
        std::fprintf(stderr, "simulation trap (UnreachableQuirk) at logical time %.6f s: %s\n", session->game().now().seconds(), e.what());
        std::fflush(stderr);
        if (!selftest && !log.terminal()) platform::show_fatal_error(log, std::string("simulation trap: ") + e.what());
        return kExitTrap;
    }
    const double wall = static_cast<double>(p->now_ns() - wall0) * 1e-9;

    const app::SessionStats& st = session->stats();
    const GameState& gs = session->game().state();
    if (selftest) {
        std::printf("selftest: %.3f s logical in %.3f s wall, %u frames presented (%.1f/s), vsync %s\n",
                    session->game().now().seconds(), wall, r.frames, r.frames / (wall > 0 ? wall : 1.0), p->vsync_active() ? "on" : "off");
        std::printf("selftest: %llu steps (%llu clamped to 100 ms), %llu scenes rendered, %llu new pictures, %u scripted taps\n",
                    static_cast<unsigned long long>(st.steps), static_cast<unsigned long long>(st.clamped),
                    static_cast<unsigned long long>(st.renders), static_cast<unsigned long long>(st.images), script.taps());
        std::printf("selftest: audio blocks produced %llu (%.2f s of PCM)\n", static_cast<unsigned long long>(st.audio_blocks),
                    static_cast<double>(st.audio_blocks) * kAudioBlock.seconds());
        if (const app::AudioPipe* pipe = session->audio()) {
            const app::AudioPipeStats& as = pipe->stats();
            const double ms = 1000.0 / pipe->device_rate();
            std::printf("selftest: audio device %u Hz, target %zu frames (%.1f ms); queue before push min %zu (%.1f ms) max %zu (%.1f ms)\n",
                        pipe->device_rate(), pipe->target_frames(), pipe->target_frames() * ms, as.queue_min, as.queue_min * ms,
                        as.queue_max, as.queue_max * ms);
            std::printf("selftest: audio underruns %llu, silence inserted %llu frames, silent frames dropped %llu, clears %llu, "
                        "block overlaps %llu, trim %d..%d ppm (now %d)\n",
                        static_cast<unsigned long long>(as.underruns), static_cast<unsigned long long>(as.silence_inserted),
                        static_cast<unsigned long long>(as.silence_dropped), static_cast<unsigned long long>(as.clears),
                        static_cast<unsigned long long>(as.overlaps), as.trim_min, as.trim_max, as.trim);
            for (std::size_t i = 0; i < windows.size(); ++i) {
                if (windows[i].max == 0 && windows[i].min == ~std::size_t{0}) continue;
                std::printf("selftest:   %3zu-%3zu s: queue %.1f..%.1f ms, underruns %llu, trim %d..%d ppm\n", i * 10, i * 10 + 10,
                            windows[i].min * ms, windows[i].max * ms, static_cast<unsigned long long>(windows[i].underruns),
                            windows[i].trim_min, windows[i].trim_max);
            }
        } else {
            std::printf("selftest: no audio device output\n");
        }
        if (session->game().scene().kind == SceneKind::Gameplay)
            std::printf("selftest: final camera %d,%d\n", static_cast<int>(session->game().scene().game.camera_x),
                        static_cast<int>(session->game().scene().game.camera_y));
        std::printf("selftest: final scene %s, level %u, expert %u, lives %u, score %lu (ScoreHigh:ScoreLow %04X:%04X), demo %u, quit %s\n",
                    scene_name(session->game().scene()), gs.game.current_level, gs.game.expert_mode, gs.game.lives,
                    static_cast<unsigned long>((static_cast<u32>(gs.game.score_high) << 16) | gs.game.score_low), gs.game.score_high,
                    gs.game.score_low, gs.input_log.demo_playback, session->quit_requested() ? "yes" : "no");
        if (!o.selftest_shot.empty()) {
            if (last_presented.width == 0 || !shell::write_png(o.selftest_shot, last_presented.width, last_presented.height, last_presented.xrgb)) {
                std::fprintf(stderr, "selftest: cannot write %s\n", o.selftest_shot.c_str());
                return kExitError;
            }
            std::printf("selftest: wrote %s (%dx%d, pixel aspect %.4f)\n", o.selftest_shot.c_str(), last_presented.width,
                        last_presented.height, last_presented.pixel_aspect);
        }
    } else {
        std::printf("done: %u frames presented in %.1f s, %.1f s of game time, vsync %s\n", r.frames, wall,
                    session->game().now().seconds(), p->vsync_active() ? "on" : "off");
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    const shell::Options options = shell::parse_options(argc, argv);
    // Before any output: a Windows-subsystem program has no console of its own.
    platform::AppLog log(platform::connect_terminal());
    if (!options.error.empty() || options.help) {
        std::fprintf(options.error.empty() ? stdout : stderr, "%s%s", options.error.empty() ? "" : (options.error + "\n").c_str(),
                     shell::usage());
        return options.error.empty() ? 0 : kExitUsage;
    }
    if (options.version) {
        std::printf("Prehistorik 2 Definitive %s\n", PRE2_VERSION_FULL);
        return 0;
    }
    try {
        if (options.platform_selftest) return platform_selftest();
        log.open(platform::pref_path());
        return run_program(options, log);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        std::fflush(stderr);
        if (!options.platform_selftest && options.selftest_seconds <= 0.0) platform::show_fatal_error(log, e.what());
        return kExitError;
    }
}
