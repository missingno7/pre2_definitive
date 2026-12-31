// Command line.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace pre2::shell {

struct Options {
    bool platform_selftest = false; // --platform-selftest: headless, ~120 frames, exit code
    int frames = 0;                 // --frames N: leave after N presented frames (0: run until closed)
    bool no_audio = false;          // --no-audio
    bool f11_fire = false;          // --f11-fire: F11 goes to the game (fire), not fullscreen
    bool touch = false;             // --touch: on-screen touch controls (the mouse is one finger)
    std::string data;               // --data DIR
    std::string export_pack, check_pack, test_pack;
    std::vector<std::string> packs;
    std::string settings_file;      // --settings FILE: instead of <user data folder>/settings.json
    bool handheld = false;                  // the defaults of a console (app::default_settings), no window
    bool no_settings_file = false;  // --no-settings-file: defaults, nothing read or written
    // Settings for this run only (--<key> VALUE, and the older --fullscreen, --integer,
    // --linear, --no-vsync), in order: key, value.
    std::vector<std::pair<std::string, std::string>> settings;
    int year = -1;                  // --year N: the calendar year the game sees (default: today's)
    int level = -1;                 // --level N: direct start (testing)
    bool expert = false;            // --expert: with --level
    double selftest_seconds = 0.0;  // --selftest SECONDS: scripted run of the real game
    std::string selftest_shot;      // --selftest-shot FILE: the last presented picture as PNG
    std::string selftest_screen;        // --selftest-screen FILE: the window as the renderer drew it, compared with the above
    std::string selftest_window_shot;   // --selftest-window-shot FILE: the window (picture + UI)
    std::string selftest_menu;      // --selftest-menu overlay|pause|levels: open it at the end
    bool selftest_idle = false;     // --selftest-idle: no scripted input (the attract demo comes up)
    std::string selftest_frames;    // --selftest-frames DIR: every presented picture as a PNG, fixed steps
    double selftest_fps = 50.0;     // --selftest-fps N: pictures per second of game time
    double selftest_from = 0.0;     // --selftest-from SECONDS: pictures from this game time on
    bool camera_debug = false;      // --camera-debug: the presentation camera's overlay over gameplay pictures
    bool help = false;
    bool version = false;           // --version
    std::string error;              // set when the arguments are not understood
};

Options parse_options(int argc, char** argv);
const char* usage();

}  // namespace pre2::shell
