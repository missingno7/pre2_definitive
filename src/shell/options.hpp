// Command line.
#pragma once

#include <string>

namespace pre2::shell {

struct Options {
    bool selftest = false;          // --platform-selftest: headless, ~120 frames, exit code
    int frames = 0;                 // --frames N: leave after N presented frames (0: run until closed)
    bool fullscreen = false;        // --fullscreen
    bool integer_scaling = false;   // --integer
    bool linear = false;            // --linear
    bool no_vsync = false;          // --no-vsync
    bool no_audio = false;          // --no-audio
    bool help = false;
    std::string error;              // set when the arguments are not understood
};

Options parse_options(int argc, char** argv);
const char* usage();

}  // namespace pre2::shell
