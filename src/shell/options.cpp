#include "shell/options.hpp"

#include <cstdlib>
#include <string>

namespace pre2::shell {

const char* usage() {
    return "pre2 [options]\n"
           "  --data DIR           the folder with the original game files (else $PRE2_GAME_DATA,\n"
           "                       <exe folder>/gamedata, <user data folder>/gamedata)\n"
           "  --fullscreen         start fullscreen (Alt+Enter or F11 toggles)\n"
           "  --f11-fire           F11 is the game's alternate fire key, not the fullscreen toggle\n"
           "  --integer            integer scaling\n"
           "  --linear             linear filtering (default: nearest)\n"
           "  --no-vsync           do not wait for the display\n"
           "  --no-audio           no sound\n"
           "  --frames N           exit after N presented frames\n"
           "  --level N            testing: start a game at level N (0..15), skipping the start-up\n"
           "  --expert             testing: with --level, in expert mode\n"
           "  --selftest SECONDS   run the real game for SECONDS of logical time with a scripted\n"
           "                       key schedule, print statistics, exit 0 on success\n"
           "  --selftest-shot FILE with --selftest: write the last presented picture (PNG)\n"
           "  --platform-selftest  headless check of the platform layer; exit code 0 on success\n"
           "  --version            print the version\n";
}

Options parse_options(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const bool has_value = i + 1 < argc;
        if (a == "--platform-selftest") o.platform_selftest = true;
        else if (a == "--fullscreen") o.fullscreen = true;
        else if (a == "--integer") o.integer_scaling = true;
        else if (a == "--linear") o.linear = true;
        else if (a == "--no-vsync") o.no_vsync = true;
        else if (a == "--no-audio") o.no_audio = true;
        else if (a == "--f11-fire") o.f11_fire = true;
        else if (a == "--expert") o.expert = true;
        else if (a == "--help" || a == "-h") o.help = true;
        else if (a == "--version") o.version = true;
        else if (a == "--frames" && has_value) o.frames = std::atoi(argv[++i]);
        else if (a == "--data" && has_value) o.data = argv[++i];
        else if (a == "--level" && has_value) {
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
        else {
            o.error = "unknown or incomplete option: " + a;
            break;
        }
    }
    if (o.error.empty() && o.expert && o.level < 0) o.error = "--expert needs --level";
    return o;
}

}  // namespace pre2::shell
