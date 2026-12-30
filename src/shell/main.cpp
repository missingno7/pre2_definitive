// Prehistorik 2 Definitive: the program.
//
// Finds the game files, reads the settings, starts the platform (window, audio, input) and runs
// app::GameSession behind app::Host in the main loop of app_loop.hpp: wall-clock time measured
// here becomes logical time, input goes to the host (the game gets keys; the overlay, the pause
// dialog and the touch controls the rest), the picture for the current time is presented at the
// display's pace with the UI layer over it, and the game's audio is queued to the device.

#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "app/display_layout.hpp"
#include "app/game_session.hpp"
#include "app/host.hpp"
#include "app/settings.hpp"
#include "app/touch_controls.hpp"
#include "assets/error.hpp"
#include "assets/integrity.hpp"
#include "assets/source.hpp"
#include "core/trap.hpp"
#include "game/scene.hpp"
#include "platform/app_log.hpp"
#include "platform/entry.hpp"
#include "platform/platform.hpp"
#include "platform/user_folders.hpp"
#include "render/regions.hpp"
#include "pre2_build_info.hpp"
#include "shell/app_loop.hpp"
#include "shell/notice.hpp"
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
    platform::print_err("platform-selftest FAILED: %s%s%s\n", what, detail.empty() ? "" : ": ", detail.c_str());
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
    if (!same_rect(fit_frame(1920, 1080, 320, 200, pa, def::FrameScale::stretch), 0, 0, 1920, 1080))
        return fail_check("stretch ignores pixel aspect");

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

// ---- game data ----------------------------------------------------------------------------------

struct DataFolder {
    std::filesystem::path dir;                   // empty: none found
    std::vector<std::filesystem::path> searched;
};

// True when `folder` has a file named SPRITES.SQZ (in any letter case): the mark of a folder
// with the original game in it.
bool holds_game_files(const std::filesystem::path& folder) {
    std::error_code ec;
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::string name = it->path().filename().string();
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (name == "sprites.sqz") return true;
    }
    return false;
}

// --data, then PRE2_GAME_DATA (either is taken as given), then the first of: an existing
// <exe folder>/gamedata, the exe folder itself when the game files lie in it, an existing
// <user data folder>/gamedata, an existing <external storage>/gamedata.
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
    const std::filesystem::path exe_folder = platform::base_path();
    for (const std::filesystem::path& base : {exe_folder, platform::pref_path(), platform::external_storage_path()}) {
        if (base.empty()) continue;
        const std::filesystem::path p = base / "gamedata";
        r.searched.push_back(p);
        std::error_code ec;
        const bool exists = std::filesystem::is_directory(p, ec);
        // The program dropped into the folder of the original game: the files lie beside it.
        // A gamedata folder without the game in it (the package's, copied along) does not hide them.
        if (base == exe_folder && !(exists && holds_game_files(p))) {
            r.searched.push_back(base);
            if (holds_game_files(base)) {
                r.dir = base;
                return r;
            }
        }
        if (exists) {
            r.dir = p;
            return r;
        }
    }
    return r;
}

// What check_game_files found, for the log and the error message: the missing files on one line,
// every other file on its own.
std::string describe_game_files(const std::vector<assets::FileReport>& reports) {
    std::string missing, others;
    std::size_t missing_count = 0;
    for (const assets::FileReport& r : reports) {
        if (r.finding == assets::FileFinding::Missing) {
            missing += (missing_count++ ? ", " : "") + r.name;
        } else {
            others += "  " + r.name + ": " + r.detail + "\n";
        }
    }
    if (missing_count == assets::kGameFiles.size()) return "  none of the " + std::to_string(missing_count) + " game files is there\n";
    if (missing_count) missing = "  missing: " + missing + "\n";
    return missing + others;
}

// The game cannot start without every file that holds more than music.
bool stops_the_game(const assets::FileReport& r) {
    return r.finding == assets::FileFinding::Missing || r.finding == assets::FileFinding::Unreadable || r.finding == assets::FileFinding::Damaged;
}

// ---- the scripted self-test --------------------------------------------------------------------

// Input for --selftest, decided on logical time and on what the game shows. Keys: taps Space and
// Enter (alternately, once a second) through the start-up screens, the front end and the mode
// screen; in a live game holds Right and taps Up (jump) and Space (fire) in turn. Touch (--touch):
// the same through the on-screen controls: taps in the menus, the stick pushed right and JUMP /
// BASH taps in a live game.
class Script {
public:
    explicit Script(bool touch) : touch_(touch) {}

    void step(app::Host& h, int window_w, int window_h) {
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
    unsigned taps() const { return taps_; }

private:
    static constexpr u64 kStick = 100, kTap = 101;

    void finger(app::Host& h, app::PointerInput::Phase phase, u64 id, float x, float y) {
        app::PointerInput p;
        p.phase = phase;
        p.id = id;
        p.x = x;
        p.y = y;
        h.pointer(p);
    }
    void touch_step(app::Host& h, double t, bool playing, float w, float hgt) {
        using Phase = app::PointerInput::Phase;
        const app::TouchLayout l = app::touch_layout(w, hgt);
        if (tap_down_ && t >= release_at_) {
            finger(h, Phase::Up, kTap, tap_x_, tap_y_);
            tap_down_ = false;
        }
        // The stick: planted at the left and pushed right while a live game runs.
        if (playing != right_) {
            const float x = 0.2f * w, y = 0.7f * hgt;
            if (playing) {
                finger(h, Phase::Down, kStick, x, y);
                finger(h, Phase::Move, kStick, x + l.stick.r, y);
            } else {
                finger(h, Phase::Up, kStick, x + l.stick.r, y);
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
            finger(h, Phase::Down, kTap, tap_x_, tap_y_);
            tap_down_ = true;
            release_at_ = t + 0.15;
            next_tap_ = t + (playing ? 0.6 : 1.0);
            ++taps_;
        }
    }

    bool touch_ = false;
    Key tap_ = Key::None;
    bool tap_down_ = false;
    float tap_x_ = 0, tap_y_ = 0;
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

// The window as the player sees it: the picture letterboxed as present() places it, the UI
// layer stretched over it. For --selftest-window-shot.
std::vector<u32> compose_window(int ww, int wh, const platform::VideoFrame& f, const platform::UiLayer& ui, def::FrameScale frame_scale, def::Filter filter) {
    std::vector<u32> out(static_cast<std::size_t>(ww) * static_cast<std::size_t>(wh), 0xFF000000u);
    const platform::PixelRect r = platform::fit_frame(ww, wh, f.width / f.density, f.height / f.density, f.pixel_aspect, frame_scale);
    auto mode = def::scaler(filter);
    if (f.density > 1) mode = {"HD", 1, mode.sampling};
    std::vector<def::Color> source(f.xrgb.size()), scratch;
    std::transform(f.xrgb.begin(), f.xrgb.end(), source.begin(), [](u32 c) {
        return def::Color{u8(c >> 16), u8(c >> 8), u8(c), 255};
    });
    const auto pixels = def::prepare(mode, f.width, f.height, source, scratch);
    const int w = f.width * mode.factor, h = f.height * mode.factor;
    auto read = [&](int x, int y) { return pixels[std::clamp(y, 0, h - 1) * w + std::clamp(x, 0, w - 1)]; };
    for (int y = 0; y < r.h; ++y) {
        const double sy = (y + 0.5) * h / r.h;
        for (int x = 0; x < r.w; ++x) {
            const double sx = (x + 0.5) * w / r.w;
            auto pixel = read(int(sx), int(sy));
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

app::PadInput pad_input(const platform::PadEvent& e) {
    using app::PadInput;
    if (e.is_direction) {
        static_assert(static_cast<int>(PadInput::StickUp) == 4 && static_cast<int>(PadInput::Right) == static_cast<int>(platform::PadDirection::Right));
        return static_cast<PadInput>(static_cast<int>(e.direction) + (e.stick ? static_cast<int>(PadInput::StickUp) : 0));
    }
    switch (e.button) {
        case platform::PadButton::South: return PadInput::South;
        case platform::PadButton::East: return PadInput::East;
        case platform::PadButton::West: return PadInput::West;
        case platform::PadButton::North: return PadInput::North;
        case platform::PadButton::Back: return PadInput::Back;
        case platform::PadButton::Guide: return PadInput::Guide;
        case platform::PadButton::Start: return PadInput::Start;
        case platform::PadButton::LeftStick: return PadInput::LeftStick;
        case platform::PadButton::RightStick: return PadInput::RightStick;
        case platform::PadButton::LeftShoulder: return PadInput::LeftShoulder;
        case platform::PadButton::RightShoulder: return PadInput::RightShoulder;
        case platform::PadButton::LeftTrigger: return PadInput::LeftTrigger;
        case platform::PadButton::RightTrigger: return PadInput::RightTrigger;
        case platform::PadButton::Count: break;
    }
    return PadInput::Count;
}

app::PadStyle pad_style(platform::PadLabels l) {
    return l == platform::PadLabels::PlayStation ? app::PadStyle::PlayStation : l == platform::PadLabels::Nintendo ? app::PadStyle::Nintendo : app::PadStyle::Xbox;
}

app::KeyChars key_chars(const platform::Platform& p) {
    app::KeyChars chars{};
    for (std::size_t i = 0; i < chars.size(); ++i) chars[i] = p.key_char(static_cast<Key>(i));
    return chars;
}

// The settings that live in the platform: window, display, audio gain.
void apply_setting(platform::Platform& p, const app::Settings& s, app::SettingId id) {
    using app::SettingId;
    switch (id) {
        case SettingId::Fullscreen: p.set_fullscreen(s.fullscreen); return;
        case SettingId::WindowScale: {
            int w = 0, h = 0;
            app::window_size_for(s, w, h);
            p.set_window_size(w, h);
            return;
        }
        case SettingId::Vsync: p.set_vsync(s.vsync); return;
        case SettingId::ScaleMode: p.set_frame_scale(s.frame_scale); return;
        case SettingId::Filter: p.set_filter(s.filter); return;
        case SettingId::Volume:
        case SettingId::Mute: p.audio().set_gain(s.mute ? 0.0f : static_cast<float>(s.volume) / 100.0f); return;
        default: break;
    }
}

// ---- a diagnostic ------------------------------------------------------------------------------

// Today's year (UTC).
int calendar_year() {
    const std::time_t now = std::time(nullptr);
    const std::tm* utc = std::gmtime(&now);
    return utc != nullptr ? 1900 + utc->tm_year : 1993;
}

// A play field that stays black for a second while the game shows a level with a picture is
// written to the log once, with the state that decides the picture (level, camera, region,
// widths). Such a picture was reported from play and could not be reproduced; this is the
// evidence for the next time. It reads the scene and the presented frame only.
class BlackWatch {
public:
    void look(const Scene& scene, const app::FrameView& f, LogicalTime now, bool paused) {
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

private:
    // Every fourth pixel of every fourth play-field row is literal black.
    static bool black(const app::FrameView& f) {
        const int rows = std::min(f.height, kViewHeight);
        for (int y = 0; y < rows; y += 4)
            for (int x = 0; x < f.width; x += 4)
                if ((f.xrgb[static_cast<std::size_t>(y) * static_cast<std::size_t>(f.width) + static_cast<std::size_t>(x)] & 0x00FFFFFFu) != 0) return false;
        return true;
    }

    LogicalTime since_{};
    bool since_set_ = false;
    bool reported_ = false;
};

// ---- the program --------------------------------------------------------------------------------

// kTouchDevice: the picture fills a screen that can be touched, there is no window, no command line.
// kConsole: it has buttons of its own as well.
#if defined(__ANDROID__)
constexpr bool kTouchDevice = true, kConsole = false;
constexpr const char* kDataHint = "Choose the original game files again.";

// The app's entry screen (android/ Pre2Activity) shows this and asks for the files again.
void show_data_problem(const platform::AppLog&, const std::string&, const std::string& what) {
    std::ofstream(platform::pref_path() / "gamedata_problem.txt", std::ios::binary) << what;
}
#elif defined(__vita__) || defined(__SWITCH__)
constexpr bool kTouchDevice = true, kConsole = true;
constexpr const char* kDataHint = "Copy all files of the original game into that folder.";

void show_data_problem(const platform::AppLog&, const std::string& message, const std::string&) {
    platform::PlatformConfig cfg;
    cfg.audio = false;
    cfg.fullscreen = true;
    platform::Platform p(cfg);
    shell::show_notice(p, message);
}
#else
constexpr bool kTouchDevice = false, kConsole = false;
constexpr const char* kDataHint = "Copy the original game files there (again, if they are damaged), or use --data DIR or the environment variable PRE2_GAME_DATA.";

void show_data_problem(const platform::AppLog& log, const std::string& message, const std::string&) { platform::show_fatal_error(log, message); }
#endif

// The beginning of a long list, for a screen that cannot be scrolled. The log has all of it.
[[maybe_unused]] std::string first_lines(const std::string& text, int most) {
    std::size_t at = 0;
    for (int i = 0; i < most; ++i) {
        at = text.find('\n', at);
        if (at == std::string::npos || ++at >= text.size()) return text;
    }
    return text.substr(0, at) + "  and " + std::to_string(std::count(text.begin() + static_cast<std::ptrdiff_t>(at), text.end(), '\n')) + " more\n";
}

int run_program(const shell::Options& o, const platform::AppLog& log) {
    const bool small_device = kTouchDevice || o.handheld;
    const DataFolder data = find_game_data(o);
    // A console's folder is there from the first start on, empty.
    if (data.dir.empty() || (kConsole && !holds_game_files(data.dir))) {
        std::string msg = "Prehistorik 2: no game data folder found. Searched:\n";
        for (const auto& p : data.searched) msg += "  " + p.string() + "\n";
        msg += kDataHint;
        platform::print_err("%s\n", msg.c_str());
        if (o.selftest_seconds <= 0.0 && !log.terminal()) show_data_problem(log, msg, "No game files were found.");
        return kExitGameData;
    }

    // Settings: defaults < file < command line (the command line is never saved).
    std::filesystem::path settings_path;
    if (!o.no_settings_file) {
        if (!o.settings_file.empty()) settings_path = o.settings_file;
        else if (const std::filesystem::path pref = platform::pref_path(); !pref.empty()) settings_path = pref / "settings.json";
    }
    app::SettingsStore store(settings_path, app::default_settings(small_device));
    if (!o.no_settings_file) store.load();
    for (const std::string& w : store.warnings()) platform::print_err("%s\n", w.c_str());
    for (const auto& [key, value] : o.settings) {
        std::string error;
        if (!store.override_setting(key, value, error)) {
            platform::print_err("%s\n", error.c_str());
            return kExitUsage;
        }
    }
    if (!settings_path.empty()) platform::print_out("settings: %s\n", settings_path.string().c_str());
    // The level select's progress lives beside the settings file (in memory with --no-settings-file).
    app::ProgressStore progress(settings_path.empty() ? std::filesystem::path{} : settings_path.parent_path() / "progress.json");
    progress.load();
    const app::Settings& s0 = store.active();

    platform::PlatformConfig cfg;
    cfg.title = "Prehistorik 2";
    app::window_size_for(s0, cfg.window_width, cfg.window_height);
    cfg.fullscreen = s0.fullscreen;
    cfg.frame_scale = s0.frame_scale;
    cfg.filter = s0.filter;
    cfg.vsync = s0.vsync;
    cfg.audio = !o.no_audio;
    cfg.f11_fullscreen = !o.f11_fire;

    // Game data first: a missing or invalid file is reported before any window opens.
    app::SessionOptions so;
    if (o.level >= 0) so.direct_start = Game::DirectStart{static_cast<u8>(o.level), o.expert};
    so.camera_debug = o.camera_debug;
    so.modern_camera = s0.modern_camera;
    so.responsive_controls = s0.responsive_controls;
    // The widescreen simulation's width for the first level start (the host keeps it current).
    so.wide_simulation_width = static_cast<u16>(app::simulation_width(s0, cfg.window_width, cfg.window_height));
    std::unique_ptr<app::GameSession> session;
    std::string notes;   // the files that are not as a known release has them
    auto data_error = [&](const std::string& what) {
        const std::string msg = "Prehistorik 2: some of the original game files are missing or damaged.\n" + (kConsole ? first_lines(what, 8) : what) +
                                "  folder searched: " + data.dir.string() +
                                "\n" + kDataHint;
        platform::print_err("%s\n", msg.c_str());
        if (o.selftest_seconds <= 0.0 && !log.terminal()) show_data_problem(log, msg, what);
        return kExitGameData;
    };
    try {
        const std::vector<assets::FileReport> reports = assets::check_game_files(assets::FolderSource(data.dir));
        notes = describe_game_files(reports);
        if (std::any_of(reports.begin(), reports.end(), stops_the_game)) return data_error(notes);
        if (!notes.empty())
            platform::print_err("game data: these files are not as a known release has them. Copy a damaged one again from "
                                "your original game.\n%s", notes.c_str());
        // The game's clock year is the calendar's (ReadClockYear): from 1996 on the program
        // opens with the late-year credits page, as the original does on such a date.
        GameConfig config = app::program_config();
        config.clock_year = read_clock_year(static_cast<unsigned>(o.year >= 0 ? o.year : calendar_year()));
        config.skippable_intro = s0.skip_intro;
        session = std::make_unique<app::GameSession>(data.dir, config, so);
    } catch (const assets::AssetError& e) {
        return data_error(std::string("  ") + e.what() + "\n" + notes);
    } catch (const UnreachableQuirk& e) {
        platform::print_err("simulation trap (UnreachableQuirk) at start-up: %s\n", e.what());
        return kExitTrap;
    }
    platform::print_out("game data: %s\n", data.dir.string().c_str());

    auto p = std::make_unique<platform::Platform>(cfg);
    std::array<std::filesystem::path, 16> files;
    unsigned candidates = 0;
    for (int level = 0; level < 16; ++level) {
        char file[24];
        std::snprintf(file, sizeof file, "tiles-%02d.bmp", level);
        files[level] = data.dir / file;
        std::error_code ec;
        if (std::filesystem::is_regular_file(files[level], ec)) candidates |= 1u << level;
    }
    if (candidates) session->set_tile_source(candidates, [files](int level, int& side) {
        auto pixels = platform::load_tiles(files.at(level), side);
        platform::print_out("Tiles %02d: %s\n", level, pixels.empty() ? "unreadable" : "decoded");
        return pixels;
    });
    session->open_audio(p->audio().available() ? static_cast<u32>(p->audio().sample_rate()) : 0, p->audio().channels());
    platform::print_out("audio: %s", p->audio().available() ? "on" : (o.no_audio ? "off (--no-audio)" : "unavailable"));
    if (p->audio().available()) platform::print_out(" (%d Hz, %d ch, target queue %.0f ms)", p->audio().sample_rate(), p->audio().channels(), so.audio_target_ms);
    platform::print_out("\n");
    for (std::size_t i = 0; i < app::kSettingCount; ++i) {
        const auto id = static_cast<app::SettingId>(i);
        if (id != app::SettingId::Fullscreen && id != app::SettingId::WindowScale) apply_setting(*p, s0, id);
    }

    app::HostOptions ho;
    // Keep scripted runs independent of hardware connected to the build machine.
    ho.touch = kTouchDevice || o.touch || (o.selftest_seconds <= 0 && p->has_touchscreen());
    ho.pad_first = kConsole || o.handheld;
    ho.windowed = !small_device;
    ho.audio_available = p->audio().available();
    ho.vsync_supported = !s0.vsync || p->vsync_active();
    ho.direct_start = so.direct_start.has_value();
#ifdef PRE2_TTF
    constexpr bool command_ui = true;
#else
    constexpr bool command_ui = false;
#endif
    app::Host host(*session, store, ho, &progress, command_ui);
    {
        int w = 0, h = 0;
        p->window_size(w, h);
        host.set_window(w, h);
    }

    const bool selftest = o.selftest_seconds > 0.0;
    const LogicalDuration selftest_end = LogicalDuration::from_ns(static_cast<i64>(o.selftest_seconds * 1e9));
    Script script(ho.touch);
    std::vector<float> audio_buf;
    // Queue depth (frames, before each push) per 10 s window of logical time, for the report.
    struct Window { std::size_t min = ~std::size_t{0}, max = 0; u64 underruns = 0; int trim_min = 0, trim_max = 0; };
    std::vector<Window> windows;
    platform::VideoFrame last_presented;
    platform::UiLayer last_ui;
    BlackWatch black_watch;
    bool audio_paused = false;
    bool mouse_down = false;
    constexpr u64 kMouseFinger = ~u64{0};
    // --selftest-menu: frames shown with the menu open, and the game time when it opened.
    int menu_frames = -1;
    LogicalTime menu_opened_at{};
    bool menu_time_kept = true;
    // --selftest-frames: every presented picture, one fixed step of game time apart.
    const bool capturing = selftest && !o.selftest_frames.empty();
    const LogicalDuration capture_step = LogicalDuration::from_ns(static_cast<i64>(1e9 / o.selftest_fps));
    unsigned captured = 0;
    bool capture_failed = false;
    std::ofstream audio_trace;
    if (const char* trace_path = std::getenv("PRE2_AUDIO_TRACE"); trace_path && *trace_path) {
        audio_trace.open(trace_path, std::ios::out | std::ios::trunc);
        if (audio_trace.is_open()) audio_trace << "wall_ns,logical_ns,loop_gap_ns,pump_ns,path,queue_before,produced,queue_after,push_ok,clear,pipe_underruns\n";
        else platform::print_err("audio trace: could not open %s\n", trace_path);
    }
    i64 previous_audio_wall = -1;
    if (capturing) {
        std::error_code ec;
        std::filesystem::create_directories(o.selftest_frames, ec);
    }

    shell::LoopHooks hooks;
    hooks.key = [&](const KeyEvent& k) { host.key(k.key, k.down); };
    hooks.pad = [&](const platform::PadEvent& e) { host.pad(pad_input(e), e.down, pad_style(e.labels), e.pad); };
    hooks.pad_removed = [&] { host.pad_removed(); };
    hooks.back = [&] { host.back(); };
    hooks.pointer = [&](const platform::PointerEvent& e) {
        int w = 0, h = 0;
        p->window_size(w, h);
        app::PointerInput in;
        in.x = e.x * static_cast<float>(w);
        in.y = e.y * static_cast<float>(h);
        if (e.device == platform::PointerEvent::Device::Finger) {
            in.finger = true;
            in.id = e.id;
            in.phase = e.phase == platform::PointerEvent::Phase::Down   ? app::PointerInput::Phase::Down
                       : e.phase == platform::PointerEvent::Phase::Move ? app::PointerInput::Phase::Move
                       : e.phase == platform::PointerEvent::Phase::Up   ? app::PointerInput::Phase::Up
                                                                        : app::PointerInput::Phase::Cancel;
        } else {
            // The left mouse button is one finger.
            in.id = kMouseFinger;
            if (e.phase == platform::PointerEvent::Phase::Move) {
                if (!mouse_down) return;
                in.phase = app::PointerInput::Phase::Move;
            } else {
                if (e.id != 1) return;
                mouse_down = e.phase == platform::PointerEvent::Phase::Down;
                in.phase = mouse_down ? app::PointerInput::Phase::Down : app::PointerInput::Phase::Up;
            }
        }
        host.pointer(in);
    };
    hooks.window = [&](const platform::WindowEvent& w) {
        switch (w.kind) {
            case platform::WindowEvent::Kind::Resized: host.set_window(w.width, w.height); break;
            case platform::WindowEvent::Kind::FullscreenChanged: host.note_fullscreen(w.fullscreen); break;
            case platform::WindowEvent::Kind::FocusLost:
            case platform::WindowEvent::Kind::Suspended: host.focus_lost(); break;
            default: break;
        }
    };
    hooks.after_input = [&] {
        for (const app::SettingId id : host.take_changes()) apply_setting(*p, store.active(), id);
        if (host.paused() != audio_paused) {
            audio_paused = host.paused();
            if (audio_paused) host.set_key_chars(key_chars(*p));   // the layout may have changed
            p->audio().pause(audio_paused);
        }
    };
    hooks.frame_cap = [&] { return store.active().frame_cap; };
    hooks.advance = [&](LogicalDuration dt) {
        if (selftest && !o.selftest_idle && !host.paused()) {
            int w = 0, h = 0;
            p->window_size(w, h);
            script.step(host, w, h);
        }
        host.advance(dt);
        if (selftest && !o.selftest_menu.empty()) {
            if (menu_frames < 0 && session->game().now() >= selftest_end) {
                if (o.selftest_menu == "overlay") host.open_overlay();
                else if (o.selftest_menu == "levels") host.open_level_select();
                else if (o.selftest_menu == "touch") host.open_touch_editor();
                else host.open_pause();
                menu_frames = 0;
                menu_opened_at = session->game().now();
            } else if (menu_frames >= 0) {
                ++menu_frames;
                if (session->game().now() != menu_opened_at) menu_time_kept = false;
            }
        }
    };
    hooks.frame = [&] {
        const app::FrameView& f = host.frame();
        last_presented = platform::VideoFrame{f.width, f.height, f.xrgb, f.pixel_aspect, f.density, f.serial};
        black_watch.look(session->game().scene(), f, session->game().now(), host.paused());
        if (capturing && !capture_failed && session->game().now().seconds() >= o.selftest_from) {
            char name[32];
            std::snprintf(name, sizeof name, "frame-%05u.png", captured);
            const std::string path = (std::filesystem::path(o.selftest_frames) / name).string();
            if (shell::write_png(path, f.width, f.height, f.xrgb)) ++captured;
            else capture_failed = true;
        }
        return last_presented;
    };
    if (capturing) hooks.fixed_step = [&] { return capture_step; };
    hooks.ui = [&] {
        const app::UiLayer u = host.ui();
        last_ui = platform::UiLayer{u.width, u.height, u.argb, u.version, u.drawing};
        return last_ui;
    };
    hooks.fill_audio = [&](platform::AudioOutput& a) {
        if (!a.available() || host.paused()) return;
        const i64 pump_begin = audio_trace.is_open() ? p->now_ns() : 0;
        const i64 loop_gap = previous_audio_wall < 0 ? 0 : pump_begin - previous_audio_wall;
        previous_audio_wall = pump_begin;
        const std::size_t queued = a.queued_frames();
        const std::optional<app::AudioStatus> before = session->audio_status();
        const u64 underruns_before = before ? before->stats->underruns : 0;
        bool clear = false;
        session->pump_audio(queued, audio_buf, clear);
        if (clear) {
            platform::print_out("audio: queue beyond one second dropped at %.3f s\n", session->game().now().seconds());
            a.clear();
        }
        const bool push_ok = audio_buf.empty() || a.queue(std::span<const float>(audio_buf));
        if (!push_ok) platform::print_err("audio: output rejected a PCM block\n");
        if (audio_trace.is_open()) {
            const auto status = session->audio_status();
            const char* path = status ? (status->enhanced ? "enhanced" : "faithful") : "none";
            const u64 underruns = status ? status->stats->underruns : 0;
            audio_trace << pump_begin << ',' << session->game().now().to_ns() << ',' << loop_gap << ','
                        << (p->now_ns() - pump_begin) << ',' << path << ',' << queued << ','
                        << audio_buf.size() / static_cast<std::size_t>(std::max(a.channels(), 1)) << ','
                        << a.queued_frames() << ',' << (push_ok ? 1 : 0) << ',' << (clear ? 1 : 0) << ',' << underruns << '\n';
        }
        if (const std::optional<app::AudioStatus> now_status = session->audio_status();
            now_status && now_status->stats->pumps_measured > 0 && !audio_buf.empty()) {
            const app::AudioPipeStats& ps = *now_status->stats;
            const auto w = static_cast<std::size_t>(session->game().now().sec / 10);
            if (windows.size() <= w) windows.resize(w + 1);
            Window& win = windows[w];
            win.min = std::min(win.min, queued);
            win.max = std::max(win.max, queued);
            if (before && before->stats == now_status->stats) win.underruns += ps.underruns - underruns_before;
            win.trim_min = std::min(win.trim_min, ps.trim);
            win.trim_max = std::max(win.trim_max, ps.trim);
        }
    };
    hooks.done = [&] {
        if (host.quit_requested()) return true;
        if (!selftest) return false;
        if (!o.selftest_menu.empty()) return menu_frames >= 30;
        return session->game().now() >= selftest_end;
    };

    // The first console swap can take longer than the entire PCM queue.
    // Present the startup scene before the real-time loop starts producing sound.
    // Offline captures and frame-limited runs must present exactly the requested frames.
    if ((kConsole || o.handheld) && !capturing && o.frames <= 0 && p->audio().available()) {
        const i64 start = p->now_ns();
        const auto initial = hooks.frame();
        const auto ui = hooks.ui();
        p->present(initial, ui.width > 0 ? &ui : nullptr);
        if (selftest) platform::print_out("selftest: initial presentation %.1f ms at %.6f s logical\n",
                                         static_cast<double>(p->now_ns() - start) * 1e-6, session->game().now().seconds());
    }
    const i64 wall0 = p->now_ns();
    shell::LoopResult r;
    try {
        r = shell::run(*p, hooks, static_cast<unsigned>(o.frames > 0 ? o.frames : 0));
    } catch (const UnreachableQuirk& e) {
        platform::print_err("simulation trap (UnreachableQuirk) at logical time %.6f s: %s\n", session->game().now().seconds(), e.what());
        if (!selftest && !log.terminal()) platform::show_fatal_error(log, std::string("simulation trap: ") + e.what());
        return kExitTrap;
    }
    const double wall = static_cast<double>(p->now_ns() - wall0) * 1e-9;

    const app::SessionStats& st = session->stats();
    const GameState& gs = session->game().state();
    if (selftest) {
        platform::print_out("selftest: %.3f s logical in %.3f s wall, %u frames presented (%.1f/s), vsync %s\n",
                    session->game().now().seconds(), wall, r.frames, r.frames / (wall > 0 ? wall : 1.0), p->vsync_active() ? "on" : "off");
        platform::print_out("selftest: %llu steps (%llu clamped to 100 ms), %llu scenes pushed, %llu pictures rendered, %llu new pictures, "
                    "%u scripted %s\n",
                    static_cast<unsigned long long>(st.steps), static_cast<unsigned long long>(st.clamped),
                    static_cast<unsigned long long>(st.pushes), static_cast<unsigned long long>(st.renders),
                    static_cast<unsigned long long>(st.images), script.taps(), ho.touch ? "touch taps" : "key taps");
        const app::Settings& sa = store.active();
        const render::PresenterSettings& ps = session->presentation();
        platform::print_out("selftest: mode %s, presented %dx%d (pixel aspect %.4f), interpolation %s, modern camera %s, smooth transitions %s, smooth fades %s, run-ahead %s, responsive controls %s\n",
                    app::setting_text(sa, app::SettingId::Mode).c_str(), last_presented.width, last_presented.height,
                    last_presented.pixel_aspect, ps.interpolation ? "on" : "off", sa.modern_camera ? "on" : "off",
                    ps.smooth_transitions ? "on" : "off", ps.smooth_fades ? "on" : "off", ps.run_ahead ? "on" : "off",
                    sa.responsive_controls ? "on" : "off");
        platform::print_out("selftest: simulation %s, simulation view width %u\n", app::setting_text(sa, app::SettingId::Simulation).c_str(),
                    static_cast<unsigned>(session->game().view_width()));
        platform::print_out("selftest: audio blocks produced %llu (%.2f s of PCM)\n", static_cast<unsigned long long>(st.audio_blocks),
                    static_cast<double>(st.audio_blocks) * kAudioBlock.seconds());
        if (const std::optional<app::AudioStatus> pipe = session->audio_status()) {
            const app::AudioPipeStats& as = *pipe->stats;
            const double ms = 1000.0 / pipe->device_rate;
            platform::print_out("selftest: audio mode %s (setting %s)%s\n", pipe->enhanced ? "enhanced" : "original",
                        app::setting_text(sa, app::SettingId::Audio).c_str(),
                        session->enhanced_audio_error().empty() ? "" : (" - enhanced engine unavailable: " + session->enhanced_audio_error()).c_str());
            if (const app::EnhancedPipe* ep = session->enhanced_audio()) {
                const audio::EnhancedStats& es = ep->engine_stats();
                platform::print_out("selftest: enhanced audio: %llu events, %llu frames rendered, %llu tracker ticks, effects started %llu "
                            "(restarted %llu, stolen %llu), late commands %llu, limiter acted on %llu frames, music %d%%, effects %d%%, spatial %s\n",
                            static_cast<unsigned long long>(ep->stats().blocks), static_cast<unsigned long long>(es.frames),
                            static_cast<unsigned long long>(es.ticks), static_cast<unsigned long long>(es.effects_started),
                            static_cast<unsigned long long>(es.effects_restarted), static_cast<unsigned long long>(es.effects_stolen),
                            static_cast<unsigned long long>(es.late_commands), static_cast<unsigned long long>(es.peak_frames_limited),
                            sa.music_volume, sa.effects_volume, sa.spatial_effects ? "on" : "off");
            }
            platform::print_out("selftest: audio device %u Hz, target %u frames (%.1f ms); queue before push min %u (%.1f ms) max %u (%.1f ms)\n",
                        pipe->device_rate, static_cast<unsigned>(pipe->target_frames), static_cast<double>(pipe->target_frames) * ms, static_cast<unsigned>(as.queue_min), as.queue_min * ms,
                        static_cast<unsigned>(as.queue_max), as.queue_max * ms);
            platform::print_out("selftest: audio underruns %llu, silence inserted %llu frames, silent frames dropped %llu, clears %llu, "
                        "block overlaps %llu, trim %d..%d ppm (now %d)\n",
                        static_cast<unsigned long long>(as.underruns), static_cast<unsigned long long>(as.silence_inserted),
                        static_cast<unsigned long long>(as.silence_dropped), static_cast<unsigned long long>(as.clears),
                        static_cast<unsigned long long>(as.overlaps), as.trim_min, as.trim_max, as.trim);
            for (std::size_t i = 0; i < windows.size(); ++i) {
                if (windows[i].max == 0 && windows[i].min == ~std::size_t{0}) continue;
                platform::print_out("selftest:   %3u-%3u s: queue %.1f..%.1f ms, underruns %llu, trim %d..%d ppm\n", static_cast<unsigned>(i * 10), static_cast<unsigned>(i * 10 + 10),
                            windows[i].min * ms, windows[i].max * ms, static_cast<unsigned long long>(windows[i].underruns),
                            windows[i].trim_min, windows[i].trim_max);
            }
        } else {
            platform::print_out("selftest: no audio device output\n");
        }
        if (session->game().scene().kind == SceneKind::Gameplay)
            platform::print_out("selftest: final camera %d,%d\n", static_cast<int>(session->game().scene().game.camera_x),
                        static_cast<int>(session->game().scene().game.camera_y));
        platform::print_out("selftest: final scene %s, level %u, expert %u, lives %u, score %lu (ScoreHigh:ScoreLow %04X:%04X), demo %u, quit %s\n",
                    scene_name(session->game().scene()), gs.game.current_level, gs.game.expert_mode, gs.game.lives,
                    static_cast<unsigned long>(gs.game.score), static_cast<unsigned>(gs.game.score >> 16),
                    static_cast<unsigned>(gs.game.score & 0xFFFF), gs.input_log.demo_playback, host.quit_requested() ? "yes" : "no");
        if (!o.selftest_menu.empty()) {
            platform::print_out("selftest: %s open for %d frames, game time %s (%.4f s)\n", o.selftest_menu.c_str(), menu_frames,
                        menu_time_kept ? "frozen" : "MOVED", session->game().now().seconds());
            if (!menu_time_kept || menu_frames < 30) return kExitError;
        }
        if (capturing) {
            if (capture_failed) {
                platform::print_err("selftest: cannot write pictures to %s\n", o.selftest_frames.c_str());
                return kExitError;
            }
            platform::print_out("selftest: wrote %u pictures to %s (%.3f per second of game time, from %.3f s)\n", captured,
                        o.selftest_frames.c_str(), o.selftest_fps, o.selftest_from);
        }
        if (!o.selftest_shot.empty()) {
            if (last_presented.width == 0 || !shell::write_png(o.selftest_shot, last_presented.width, last_presented.height, last_presented.xrgb)) {
                platform::print_err("selftest: cannot write %s\n", o.selftest_shot.c_str());
                return kExitError;
            }
            platform::print_out("selftest: wrote %s (%dx%d, pixel aspect %.4f)\n", o.selftest_shot.c_str(), last_presented.width,
                        last_presented.height, last_presented.pixel_aspect);
        }
        if (!o.selftest_window_shot.empty()) {
            int ww = 0, wh = 0;
            p->window_size(ww, wh);
            const std::vector<u32> shot = last_presented.width > 0 && ww > 0
                                              ? compose_window(ww, wh, last_presented, last_ui, store.active().frame_scale, store.active().filter)
                                              : std::vector<u32>{};
            if (shot.empty() || !shell::write_png(o.selftest_window_shot, ww, wh, shot)) {
                platform::print_err("selftest: cannot write %s\n", o.selftest_window_shot.c_str());
                return kExitError;
            }
            platform::print_out("selftest: wrote %s (window %dx%d, UI layer %dx%d)\n", o.selftest_window_shot.c_str(), ww, wh, last_ui.width,
                        last_ui.height);
        }
        if (!o.selftest_screen.empty()) {
            int ww = 0, wh = 0;
            std::vector<u32> screen;
            if (!p->present_and_read(last_presented, last_ui.width > 0 ? &last_ui : nullptr, screen, ww, wh) || !shell::write_png(o.selftest_screen, ww, wh, screen)) {
                platform::print_err("selftest: cannot read the screen or write %s\n", o.selftest_screen.c_str());
                return kExitError;
            }
            // A graphics chip may round a colour or an edge the other way: a pixel counts when it is
            // unlike the one that should be there and all around it.
            const std::vector<u32> wanted = compose_window(ww, wh, last_presented, last_ui, store.active().frame_scale, store.active().filter);
            const auto alike = [](u32 a, u32 b) {
                for (const int sh : {16, 8, 0})
                    if (std::abs(static_cast<int>((a >> sh) & 0xFF) - static_cast<int>((b >> sh) & 0xFF)) > 10) return false;
                return true;
            };
            std::size_t wrong = 0;
            for (int y = 0; y < wh; ++y) {
                for (int x = 0; x < ww; ++x) {
                    const auto at = [&](int ax, int ay) { return static_cast<std::size_t>(ay) * static_cast<std::size_t>(ww) + static_cast<std::size_t>(ax); };
                    bool found = false;
                    for (int ay = std::max(0, y - 1); ay <= std::min(wh - 1, y + 1) && !found; ++ay)
                        for (int ax = std::max(0, x - 1); ax <= std::min(ww - 1, x + 1) && !found; ++ax) found = alike(screen[at(x, y)], wanted[at(ax, ay)]);
                    if (!found) ++wrong;
                }
            }
            platform::print_out("selftest: wrote %s (the screen, %dx%d); %u of %u pixels are not as they should be\n", o.selftest_screen.c_str(), ww, wh, static_cast<unsigned>(wrong), static_cast<unsigned>(screen.size()));
            if (wrong * 1000 > screen.size()) return kExitError;
        }
    } else {
        platform::print_out("done: %u frames presented in %.1f s, %.1f s of game time, vsync %s\n", r.frames, wall,
                    session->game().now().seconds(), p->vsync_active() ? "on" : "off");
    }
    return 0;
}

// A console starts a program without a command line: there options.txt in the program's own folder
// is one, for tests (docs/PLATFORMS.md). Words apart by white space.
shell::Options read_options(int argc, char** argv) {
    if (!kConsole || argc > 1) return shell::parse_options(argc, argv);
    std::vector<std::string> words{"pre2_definitive"};
    std::ifstream file(platform::pref_path() / "options.txt");
    for (std::string word; file >> word;) words.push_back(word);
    std::vector<char*> pointers;
    for (std::string& w : words) pointers.push_back(w.data());
    return shell::parse_options(static_cast<int>(pointers.size()), pointers.data());
}

}  // namespace

int main(int argc, char** argv) {
    const shell::Options options = read_options(argc, argv);
    // Before any output: a Windows-subsystem program has no console of its own.
    platform::AppLog log(platform::connect_terminal());
    if (!options.error.empty() || options.help) {
        if (options.error.empty()) platform::print_out("%s", shell::usage());
        else platform::print_err("%s\n%s", options.error.c_str(), shell::usage());
        return options.error.empty() ? 0 : kExitUsage;
    }
    if (options.version) {
        platform::print_out("Prehistorik 2 Definitive %s\n", PRE2_VERSION_FULL);
        return 0;
    }
    try {
        // On a console the log is the only place where a test can say something.
        if (kConsole) log.open(platform::pref_path());
        if (options.platform_selftest) return platform_selftest();
        // Elsewhere a scripted self-test writes no log file: the player's pre2.log (and the one before it)
        // stay those of real runs, where a diagnostic may be waiting to be read.
        if (!kConsole && options.selftest_seconds <= 0.0) log.open(platform::pref_path());
        return run_program(options, log);
    } catch (const std::exception& e) {
        platform::print_err("error: %s\n", e.what());
        if (!options.platform_selftest && options.selftest_seconds <= 0.0) platform::show_fatal_error(log, e.what());
        return kExitError;
    }
}
