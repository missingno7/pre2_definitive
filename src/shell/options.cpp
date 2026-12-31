#include "shell/options.hpp"
#include <definitive/command_line.hpp>

#include <cstdlib>
#include <string>

#include "app/settings.hpp"

namespace pre2::shell {

const char* usage() {
    return "pre2_definitive [options]\n"
           "  --data DIR           the folder with the original game files (else $PRE2_GAME_DATA,\n"
           "                       <exe folder>/gamedata, <user data folder>/gamedata)\n"
           "  --pack DIR           layer a named asset pack over the original level art\n"
           "  --export-pack DIR | --check-pack DIR | --test-pack DIR\n"
           "  --fullscreen         start fullscreen (Alt+Enter or F11 toggles)\n"
           "  --f11-fire           F11 is the game's alternate fire key, not the fullscreen toggle\n"
           "  --integer            integer scaling (= --integer-scaling on)\n"
           "  --integer-scaling [B] legacy spelling for --scaling integer or fit\n"
           "  --linear             linear filtering (= --filter linear)\n"
           "  --no-vsync           do not wait for the display (= --vsync off)\n"
           "  --no-audio           no sound\n"
           "  --touch              on-screen touch controls; the mouse acts as one finger\n"
           "  --handheld           a small device with buttons of its own: fullscreen, the smooth wide\n"
           "                       picture and the short start as defaults (settings changed stay)\n"
           "  --settings FILE      read and save the settings there (default: settings.json in\n"
           "                       the user data folder)\n"
           "  --no-settings-file   use the defaults; read and save no settings file\n"
           "  --frames N           exit after N presented frames\n"
           "  --year N             the calendar year the game sees (default: today's; from 1996 on\n"
           "                       the game opens with its ENJOY OLDIES page, as the original does)\n"
           "Settings for this run only (saved settings are not changed; booleans take on/off,\n"
           "true/false or 1/0, and alone mean on):\n"
           "  --mode faithful|enhanced|widescreen     --aspect 16:9|16:10|21:9|window\n"
           "  --interpolate [B]    --modern-camera [B]\n"
           "  --smooth-transitions [B]    --hud anchored|left|centre|right|none\n"
           "  --backdrop black|mirror|stretch    --window-scale 1..6    --vsync [B]\n"
           "  --frame-cap N (0 = none)    --scaling fit|integer|stretch    --filter nearest|linear|pixel-art|contour\n"
           "  --hd-tiles [B]    --pixel-aspect square|crt    --volume 0..100    --mute [B]\n"
           "  --audio original|enhanced    --music-volume 0..100    --effects-volume 0..100\n"
           "  --spatial-effects [B]        (the last three apply to the enhanced audio only)\n"
           "  --simulation classic|widescreen    --skip-intro [B] (fire ends the title screens)\n"
           "  --key-jump KEY, --key-jump-2 KEY    (primary and secondary; also --key-left, -right,\n"
           "                     -down, -strike, -strike-up, -look, -pause); KEY: a letter or digit,\n"
           "                     space enter ctrl alt left_shift up keypad_5 f1 ... or none\n"
           "  --button-jump B, --button-jump-2 B    (also --button-strike, -strike-up, -look, -pause,\n"
           "                     -menu); B: south east west north back start left_stick right_stick\n"
           "                     left_shoulder right_shoulder left_trigger right_trigger none\n"
           "  --stick-jumps [B]    the gamepad's stick jumps when pushed up\n"
           "Testing:\n"
           "  --level N            start a game at level N (0..15), skipping the start-up\n"
           "  --expert             with --level, in expert mode\n"
#ifdef PRE2_CLIENT_PROBE
           "  --selftest SECONDS   run the real game for SECONDS of logical time with a scripted\n"
           "                       input schedule (touch input with --touch), print statistics,\n"
           "                       exit 0 on success\n"
           "  --selftest-shot FILE with --selftest: write the last presented picture (PNG)\n"
           "  --selftest-window-shot FILE  with --selftest: the whole window, picture and UI\n"
           "  --selftest-screen FILE  with --selftest: the same as the graphics chip drew it, read\n"
           "                       back; exit code 1 if it is not the picture it should be\n"
           "  --selftest-menu overlay|pause|levels|touch  with --selftest: open it at the end, keep it 30\n"
           "                       frames and check the game stays paused\n"
           "  --selftest-idle      with --selftest: no scripted input, so the game runs its own\n"
           "                       course (start-up, menu, the recorded demo)\n"
           "  --selftest-frames DIR  with --selftest: write every presented picture to DIR as\n"
           "                       frame-NNNNN.png; the run then advances in fixed steps of game\n"
           "                       time instead of by the clock, without sound\n"
           "  --selftest-fps N     with --selftest-frames: pictures per second of game time (50)\n"
           "  --selftest-from SECONDS  with --selftest-frames: only from this game time on\n"
           "  --platform-selftest  headless check of the platform layer; exit code 0 on success\n"
#endif
           "  --camera-debug       draw the camera's windows, the modern camera's zone,\n"
           "                       band and lead, and sprite boxes over gameplay pictures\n"
           "                       (developer aid)\n"
           "  --version            print the version\n";
}

Options parse_options(int argc, char** argv) {
    using namespace def::cli;
    using O = Options;
    const auto legacy_scale = [](O& o, Arguments& args) {
        const std::string_view value = args.boolean();
        o.settings.emplace_back("scaling", value == "true" || value == "on" || value == "1" ? "integer" : "fit");
    };
    const Option<O> table[] = {
#ifdef PRE2_CLIENT_PROBE
        {"--platform-selftest", flag<&O::platform_selftest>},
#endif
        {"--handheld", flag<&O::handheld>},
        {"--no-audio", flag<&O::no_audio>},
        {"--f11-fire", flag<&O::f11_fire>},
        {"--touch", flag<&O::touch>},
        {"--no-settings-file", flag<&O::no_settings_file>},
        {"--expert", flag<&O::expert>},
        {"--camera-debug", flag<&O::camera_debug>},
        {"--help", flag<&O::help>},
        {"--version", flag<&O::version>},
#ifdef PRE2_CLIENT_PROBE
        {"--selftest-idle", flag<&O::selftest_idle>},
        {"-h", flag<&O::help>},
#endif
        {"--data", assign<&O::data>},
        {"--export-pack", assign<&O::export_pack>},
        {"--check-pack", assign<&O::check_pack>},
        {"--test-pack", assign<&O::test_pack>},
        {"--pack", [](O& o, Arguments& a) { o.packs.emplace_back(a.value()); }},
        {"--settings", assign<&O::settings_file>},
#ifdef PRE2_CLIENT_PROBE
        {"--selftest-shot", assign<&O::selftest_shot>},
        {"--selftest-window-shot", assign<&O::selftest_window_shot>},
        {"--selftest-screen", assign<&O::selftest_screen>},
#endif
        {"--frames", convert<&O::frames, std::atoi>},
#ifdef PRE2_CLIENT_PROBE
        {"--selftest-from", convert<&O::selftest_from, std::atof>},
#endif
        {"--fullscreen", [](O& o, Arguments&) { o.settings.emplace_back("fullscreen", "true"); }},
        {"--integer", [](O& o, Arguments&) { o.settings.emplace_back("scaling", "integer"); }},
        {"--integer-scaling", legacy_scale}, {"--integer_scaling", legacy_scale},
        {"--linear", [](O& o, Arguments&) { o.settings.emplace_back("filter", "linear"); }},
        {"--no-vsync", [](O& o, Arguments&) { o.settings.emplace_back("vsync", "false"); }},
        {"--year", [](O& o, Arguments& a) {
            o.year = std::atoi(a.value());
            if (o.year < 1980 || o.year > 9999) throw std::invalid_argument("--year: 1980..9999");
        }},
        {"--level", [](O& o, Arguments& a) {
            o.level = std::atoi(a.value());
            if (o.level < 0 || o.level > 15) throw std::invalid_argument("--level: 0..15");
        }},
#ifdef PRE2_CLIENT_PROBE
        {"--selftest", [](O& o, Arguments& a) {
            o.selftest_seconds = std::atof(a.value());
            if (!(o.selftest_seconds > 0.0)) throw std::invalid_argument("--selftest: a positive number of seconds");
        }},
        {"--selftest-menu", [](O& o, Arguments& a) {
            o.selftest_menu = a.value();
            if (o.selftest_menu != "overlay" && o.selftest_menu != "pause" &&
                o.selftest_menu != "levels" && o.selftest_menu != "touch")
                throw std::invalid_argument("--selftest-menu: overlay, pause, levels or touch");
        }},
        {"--selftest-frames", [](O& o, Arguments& a) { o.selftest_frames = a.value(); o.no_audio = true; }},
        {"--selftest-fps", [](O& o, Arguments& a) {
            o.selftest_fps = std::atof(a.value());
            if (!(o.selftest_fps >= 10.0 && o.selftest_fps <= 1000.0))
                throw std::invalid_argument("--selftest-fps: 10..1000");
        }},
#endif
    };
    Options o;
    Arguments args(argc, argv, "unknown or incomplete option: ");
    try {
        while (args.more()) {
            const auto arg = args.next();
            if (def::cli::apply(table, arg, o, args)) continue;
            app::SettingId id{};
            if (arg.starts_with("--") && app::find_setting(arg.substr(2), id)) {
                app::Settings probe;
                const bool boolean = app::set_setting(probe, id, "true") && app::set_setting(probe, id, "false");
                if (!boolean && !args.more()) throw std::invalid_argument(std::string(arg) + " needs a value");
                o.settings.emplace_back(app::setting_key(id), boolean ? args.boolean() : args.value());
            } else {
                throw std::invalid_argument("unknown or incomplete option: " + std::string(arg));
            }
        }
    } catch (const std::invalid_argument& error) {
        o.error = error.what();
    }
    if (o.error.empty() && o.expert && o.level < 0) o.error = "--expert needs --level";
#ifdef PRE2_CLIENT_PROBE
    if (o.error.empty() && (!o.selftest_window_shot.empty() || !o.selftest_screen.empty() || !o.selftest_menu.empty()) && o.selftest_seconds <= 0.0)
        o.error = "--selftest-window-shot, --selftest-screen and --selftest-menu need --selftest";
    if (o.error.empty() && (o.selftest_idle || !o.selftest_frames.empty()) && o.selftest_seconds <= 0.0)
        o.error = "--selftest-idle and --selftest-frames need --selftest";
#endif
    return o;
}

}  // namespace pre2::shell
