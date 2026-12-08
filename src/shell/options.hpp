// Command line.
#pragma once

#include <string>

namespace pre2::shell {

struct Options {
    bool platform_selftest = false; // --platform-selftest: headless, ~120 frames, exit code
    int frames = 0;                 // --frames N: leave after N presented frames (0: run until closed)
    bool fullscreen = false;        // --fullscreen
    bool integer_scaling = false;   // --integer
    bool linear = false;            // --linear
    bool no_vsync = false;          // --no-vsync
    bool no_audio = false;          // --no-audio
    bool f11_fire = false;          // --f11-fire: F11 goes to the game (fire), not fullscreen
    std::string data;               // --data DIR
    int level = -1;                 // --level N: direct start (testing)
    bool expert = false;            // --expert: with --level
    double selftest_seconds = 0.0;  // --selftest SECONDS: scripted run of the real game
    std::string selftest_shot;      // --selftest-shot FILE: the last presented picture as PNG
    bool help = false;
    bool version = false;           // --version
    std::string error;              // set when the arguments are not understood
};

Options parse_options(int argc, char** argv);
const char* usage();

}  // namespace pre2::shell
