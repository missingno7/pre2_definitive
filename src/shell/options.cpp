#include "shell/options.hpp"

#include <cstdlib>
#include <string>

#include "app/settings.hpp"

namespace pre2::shell {

const char* usage() {
    return "pre2_definitive [options]\n"
           "  --data DIR           the folder with the original game files (else $PRE2_GAME_DATA,\n"
           "                       <exe folder>/gamedata, <user data folder>/gamedata)\n"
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
           "  --camera-debug       draw the camera's windows, the modern camera's zone,\n"
           "                       band and lead, and sprite boxes over gameplay pictures\n"
           "                       (developer aid)\n"
           "  --version            print the version\n";
}

namespace {
bool is_bool_word(const std::string& s) {
    return s == "on" || s == "off" || s == "true" || s == "false" || s == "1" || s == "0";
}
}  // namespace

Options parse_options(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const bool has_value = i + 1 < argc;
        if (a == "--platform-selftest") o.platform_selftest = true;
        else if (a == "--fullscreen") o.settings.emplace_back("fullscreen", "true");
        else if (a == "--handheld") o.handheld = true;
        else if (a == "--integer") o.settings.emplace_back("scaling", "integer");
        else if (a == "--integer-scaling" || a == "--integer_scaling") {
            const std::string value = has_value && is_bool_word(argv[i + 1]) ? argv[++i] : "true";
            o.settings.emplace_back("scaling", value == "true" || value == "on" || value == "1" ? "integer" : "fit");
        } else if (a == "--linear") o.settings.emplace_back("filter", "linear");
        else if (a == "--no-vsync") o.settings.emplace_back("vsync", "false");
        else if (a == "--no-audio") o.no_audio = true;
        else if (a == "--f11-fire") o.f11_fire = true;
        else if (a == "--touch") o.touch = true;
        else if (a == "--no-settings-file") o.no_settings_file = true;
        else if (a == "--expert") o.expert = true;
        else if (a == "--camera-debug") o.camera_debug = true;
        else if (a == "--help" || a == "-h") o.help = true;
        else if (a == "--version") o.version = true;
        else if (a == "--frames" && has_value) o.frames = std::atoi(argv[++i]);
        else if (a == "--data" && has_value) o.data = argv[++i];
        else if (a == "--settings" && has_value) o.settings_file = argv[++i];
        else if (a == "--year" && has_value) {
            o.year = std::atoi(argv[++i]);
            if (o.year < 1980 || o.year > 9999) {
                o.error = "--year: 1980..9999";
                break;
            }
        } else if (a == "--level" && has_value) {
            o.level = std::atoi(argv[++i]);
            if (o.level < 0 || o.level > 15) {
                o.error = "--level: 0..15";
                break;
            }
        } else if (a == "--selftest" && has_value) {
            o.selftest_seconds = std::atof(argv[++i]);
            if (!(o.selftest_seconds > 0.0)) {
                o.error = "--selftest: a positive number of seconds";
                break;
            }
        } else if (a == "--selftest-shot" && has_value) o.selftest_shot = argv[++i];
        else if (a == "--selftest-window-shot" && has_value) o.selftest_window_shot = argv[++i];
        else if (a == "--selftest-screen" && has_value) o.selftest_screen = argv[++i];
        else if (a == "--selftest-menu" && has_value) {
            o.selftest_menu = argv[++i];
            if (o.selftest_menu != "overlay" && o.selftest_menu != "pause" && o.selftest_menu != "levels" && o.selftest_menu != "touch") {
                o.error = "--selftest-menu: overlay, pause, levels or touch";
                break;
            }
        } else if (a == "--selftest-idle") o.selftest_idle = true;
        else if (a == "--selftest-frames" && has_value) {
            o.selftest_frames = argv[++i];
            o.no_audio = true;   // the run is not paced by the clock
        } else if (a == "--selftest-fps" && has_value) {
            o.selftest_fps = std::atof(argv[++i]);
            if (!(o.selftest_fps >= 10.0 && o.selftest_fps <= 1000.0)) {   // a step is at most 100 ms
                o.error = "--selftest-fps: 10..1000";
                break;
            }
        } else if (a == "--selftest-from" && has_value) o.selftest_from = std::atof(argv[++i]);
        else if (app::SettingId id{}; a.size() > 2 && a.compare(0, 2, "--") == 0 && app::find_setting(a.substr(2), id)) {
            // A setting: booleans may stand alone.
            app::Settings probe;
            const bool boolean = app::set_setting(probe, id, "true") && app::set_setting(probe, id, "false");
            std::string value;
            if (boolean && !(has_value && is_bool_word(argv[i + 1]))) value = "true";
            else if (has_value) value = argv[++i];
            else {
                o.error = a + " needs a value";
                break;
            }
            o.settings.emplace_back(app::setting_key(id), value);
        } else {
            o.error = "unknown or incomplete option: " + a;
            break;
        }
    }
    if (o.error.empty() && o.expert && o.level < 0) o.error = "--expert needs --level";
    if (o.error.empty() && (!o.selftest_window_shot.empty() || !o.selftest_screen.empty() || !o.selftest_menu.empty()) && o.selftest_seconds <= 0.0)
        o.error = "--selftest-window-shot, --selftest-screen and --selftest-menu need --selftest";
    if (o.error.empty() && (o.selftest_idle || !o.selftest_frames.empty()) && o.selftest_seconds <= 0.0)
        o.error = "--selftest-idle and --selftest-frames need --selftest";
    return o;
}

}  // namespace pre2::shell
