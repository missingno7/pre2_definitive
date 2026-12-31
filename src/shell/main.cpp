#include <definitive/sdl_pack.hpp>
#include <iostream>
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
#include "platform/messages.hpp"
#include "platform/entry.hpp"
#include "platform/platform.hpp"
#include "platform/user_folders.hpp"
#include "shell/selftest.hpp"
#include "pre2_build_info.hpp"
#include "shell/app_loop.hpp"
#include "shell/notice.hpp"
#include "shell/options.hpp"
#include <definitive/png.hpp>
#include <definitive/sdl_paths.hpp>

using namespace pre2;

namespace {

constexpr int kExitError = 1;
constexpr int kExitUsage = 2;
constexpr int kExitGameData = 3;
constexpr int kExitTrap = 4;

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
    const std::filesystem::path exe_folder = def::sdl::base_path();
    for (const std::filesystem::path& base : {exe_folder, platform::pref_path(), def::sdl::external_storage_path()}) {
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

// ---- the program --------------------------------------------------------------------------------

// kTouchDevice: the picture fills a screen that can be touched, there is no window, no command line.
// kConsole: it has buttons of its own as well.
#if defined(__ANDROID__)
constexpr bool kTouchDevice = true, kConsole = false;
constexpr const char* kDataHint = "Choose the original game files again.";

// The app's entry screen (android/ Pre2Activity) shows this and asks for the files again.
void show_data_problem(const def::sdl::RunLog&, const std::string&, const std::string& what) {
    std::ofstream(platform::pref_path() / "gamedata_problem.txt", std::ios::binary) << what;
}
#elif defined(__vita__) || defined(__SWITCH__)
constexpr bool kTouchDevice = true, kConsole = true;
constexpr const char* kDataHint = "Copy all files of the original game into that folder.";

void show_data_problem(const def::sdl::RunLog&, const std::string& message, const std::string&) {
    platform::PlatformConfig cfg;
    cfg.audio = false;
    cfg.fullscreen = true;
    platform::Platform p(cfg);
    shell::show_notice(p, message);
}
#else
constexpr bool kTouchDevice = false, kConsole = false;
constexpr const char* kDataHint = "Copy the original game files there (again, if they are damaged), or use --data DIR or the environment variable PRE2_GAME_DATA.";

void show_data_problem(const def::sdl::RunLog& log, const std::string& message, const std::string&) { platform::show_fatal_error(log, message); }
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

int run_program(const shell::Options& o, const def::sdl::RunLog& log) {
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
    const auto pack_commands = unsigned(!o.export_pack.empty()) + !o.check_pack.empty() + !o.test_pack.empty();
    try {
        if (pack_commands > 1) throw std::invalid_argument("Choose one pack command");
        if (pack_commands || !o.packs.empty()) {
            const auto catalog = session->pack_catalog();
            if (!o.export_pack.empty()) {
                def::export_pack(catalog, o.export_pack);
                return 0;
            }
            if (!o.test_pack.empty()) {
                def::export_test_packs(catalog, o.test_pack);
                return 0;
            }
            if (!o.check_pack.empty()) {
                const auto layer = def::load_pack(catalog, o.check_pack, def::sdl::read_pack_png);
                def::report_pack(std::cout, layer);
                return std::ranges::any_of(layer.checks, [](const auto& entry) {
                    return entry.status == def::PackStatus::unknown || entry.status == def::PackStatus::invalid;
                }) ? 2 : 0;
            }
            std::vector<def::PackLayer> layers;
            for (const auto& pack : o.packs) {
                layers.push_back(def::load_pack(catalog, pack, def::sdl::read_pack_png));
                for (const auto& entry : layers.back().checks)
                    if (entry.status == def::PackStatus::unknown || entry.status == def::PackStatus::invalid)
                        platform::print_err("Pack item %s: %s\n", entry.name.c_str(), entry.detail.c_str());
            }
            session->use_pack(std::move(layers));
        }
    } catch (const std::exception& e) {
        platform::print_err("%s\n", e.what());
        return 2;
    }
    platform::print_out("game data: %s\n", data.dir.string().c_str());

    auto p = std::make_unique<platform::Platform>(cfg);
    if (p->diagnostics().enabled) session->set_diagnostics(&p->diagnostics());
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
        host.touch_pixels_per_mm(p->touch_pixels_per_mm());
    }

    std::vector<float> audio_buf;
    shell::BlackWatch black_watch;
    bool audio_paused = false;
    bool mouse_down = false;
    constexpr u64 kMouseFinger = ~u64{0};
#ifdef PRE2_CLIENT_PROBE
    const bool selftest = o.selftest_seconds > 0.0;
    const LogicalDuration selftest_end = LogicalDuration::from_ns(static_cast<i64>(o.selftest_seconds * 1e9));
    shell::Script script(ho.touch);
    // Queue depth (frames, before each push) per 10 s window of logical time, for the report.
    struct Window { std::size_t min = ~std::size_t{0}, max = 0; u64 underruns = 0; int trim_min = 0, trim_max = 0; };
    std::vector<Window> windows;
    platform::VideoFrame last_presented;
    platform::UiLayer last_ui;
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

#else
    constexpr bool selftest = false;
    constexpr bool capturing = false;
#endif
    shell::LoopHooks hooks;
    hooks.key = [&](const KeyEvent& k) { host.key(k.key, k.down); };
    hooks.pad = [&](const platform::PadEvent& e) { host.pad(app::pad_input(e.control), e.down, pad_style(e.labels), e.pad); };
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
            case platform::WindowEvent::Kind::Resized:
                host.set_window(w.width, w.height);
                host.touch_pixels_per_mm(p->touch_pixels_per_mm());
                break;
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
#ifdef PRE2_CLIENT_PROBE
        if (selftest && !o.selftest_idle && !host.paused()) {
            int w = 0, h = 0;
            p->window_size(w, h);
            script.step(host, w, h);
        }
#endif
        host.advance(dt);
#ifdef PRE2_CLIENT_PROBE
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
#endif
    };
    hooks.frame = [&] {
        const app::FrameView& f = host.frame();
        const auto picture = platform::VideoFrame{f.width, f.height, f.xrgb, f.pixel_aspect, f.density, f.serial};
        black_watch.look(session->game().scene(), f, session->game().now(), host.paused());
#ifdef PRE2_CLIENT_PROBE
        if (capturing && !capture_failed && session->game().now().seconds() >= o.selftest_from) {
            char name[32];
            std::snprintf(name, sizeof name, "frame-%05u.png", captured);
            const std::string path = (std::filesystem::path(o.selftest_frames) / name).string();
            if (def::write_png(path, f.width, f.height, f.xrgb)) ++captured;
            else capture_failed = true;
        }
#endif
#ifdef PRE2_CLIENT_PROBE
        last_presented = picture;
#endif
        return picture;
    };
#ifdef PRE2_CLIENT_PROBE
    if (capturing) hooks.fixed_step = [&] { return capture_step; };
    hooks.ui = [&] {
        last_ui = host.ui();
        return last_ui;
    };
#else
    hooks.ui = [&] { return host.ui(); };
#endif
    hooks.fill_audio = [&](platform::AudioOutput& a) {
        if (!a.available() || host.paused()) return;
#ifdef PRE2_CLIENT_PROBE
        const i64 pump_begin = audio_trace.is_open() ? p->now_ns() : 0;
        const i64 loop_gap = previous_audio_wall < 0 ? 0 : pump_begin - previous_audio_wall;
        previous_audio_wall = pump_begin;
#endif
        const std::size_t queued = a.queued_frames();
#ifdef PRE2_CLIENT_PROBE
        const std::optional<app::AudioStatus> before = session->audio_status();
        const u64 underruns_before = before ? before->stats->underruns : 0;
#endif
        bool clear = false;
        session->pump_audio(queued, audio_buf, clear);
        if (clear) {
            platform::print_out("audio: queue beyond one second dropped at %.3f s\n", session->game().now().seconds());
            a.clear();
        }
        const bool push_ok = audio_buf.empty() || a.queue(std::span<const float>(audio_buf));
        if (!push_ok) platform::print_err("audio: output rejected a PCM block\n");
#ifdef PRE2_CLIENT_PROBE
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
#endif
    };
    hooks.done = [&] {
        if (host.quit_requested()) return true;
#ifdef PRE2_CLIENT_PROBE
        if (!selftest) return false;
        if (!o.selftest_menu.empty()) return menu_frames >= 30;
        return session->game().now() >= selftest_end;
#else
        return false;
#endif
    };

    // The first console swap can take longer than the entire PCM queue.
    // Present the startup scene before the real-time loop starts producing sound.
    // Offline captures and frame-limited runs must present exactly the requested frames.
    if ((kConsole || o.handheld) && !capturing && o.frames <= 0 && p->audio().available()) {
#ifdef PRE2_CLIENT_PROBE
        const i64 start = p->now_ns();
#endif
        const auto initial = hooks.frame();
        const auto ui = hooks.ui();
        p->present(initial, ui.width > 0 ? &ui : nullptr);
#ifdef PRE2_CLIENT_PROBE
        if (selftest) platform::print_out("selftest: initial presentation %.1f ms at %.6f s logical\n",
                                         static_cast<double>(p->now_ns() - start) * 1e-6, session->game().now().seconds());
#endif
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

#ifdef PRE2_CLIENT_PROBE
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
                    shell::scene_name(session->game().scene()), gs.game.current_level, gs.game.expert_mode, gs.game.lives,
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
            if (last_presented.width == 0 || !def::write_png(o.selftest_shot, last_presented.width, last_presented.height, last_presented.xrgb)) {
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
                                              ? shell::compose_window(ww, wh, last_presented, last_ui, store.active().frame_scale, store.active().filter)
                                              : std::vector<u32>{};
            if (shot.empty() || !def::write_png(o.selftest_window_shot, ww, wh, shot)) {
                platform::print_err("selftest: cannot write %s\n", o.selftest_window_shot.c_str());
                return kExitError;
            }
            platform::print_out("selftest: wrote %s (window %dx%d, UI layer %dx%d)\n", o.selftest_window_shot.c_str(), ww, wh, last_ui.width,
                        last_ui.height);
        }
        if (!o.selftest_screen.empty()) {
            int ww = 0, wh = 0;
            std::vector<u32> screen;
            if (!p->present_and_read(last_presented, last_ui.width > 0 ? &last_ui : nullptr, screen, ww, wh) || !def::write_png(o.selftest_screen, ww, wh, screen)) {
                platform::print_err("selftest: cannot read the screen or write %s\n", o.selftest_screen.c_str());
                return kExitError;
            }
            // A graphics chip may round a colour or an edge the other way: a pixel counts when it is
            // unlike the one that should be there and all around it.
            const std::vector<u32> wanted = shell::compose_window(ww, wh, last_presented, last_ui,
                                                                  store.active().frame_scale, store.active().filter,
                                                                  p->software_renderer());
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
    } else
#endif
    {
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
    def::sdl::RunLog log(def::sdl::connect_terminal(), "pre2", "Prehistorik 2 Definitive");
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
#ifdef PRE2_CLIENT_PROBE
        if (options.platform_selftest) return shell::platform_selftest();
#endif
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
