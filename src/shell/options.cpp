#include "shell/options.hpp"

#include <cstdlib>
#include <string>

namespace pre2::shell {

const char* usage() {
    return "pre2 [options]\n"
           "  --fullscreen         start fullscreen (Alt+Enter or F11 toggles)\n"
           "  --integer            integer scaling\n"
           "  --linear             linear filtering (default: nearest)\n"
           "  --no-vsync           do not wait for the display\n"
           "  --no-audio           no sound\n"
           "  --frames N           exit after N presented frames\n"
           "  --platform-selftest  headless check of the platform layer; exit code 0 on success\n";
}

Options parse_options(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--platform-selftest") o.selftest = true;
        else if (a == "--fullscreen") o.fullscreen = true;
        else if (a == "--integer") o.integer_scaling = true;
        else if (a == "--linear") o.linear = true;
        else if (a == "--no-vsync") o.no_vsync = true;
        else if (a == "--no-audio") o.no_audio = true;
        else if (a == "--help" || a == "-h") o.help = true;
        else if (a == "--frames" && i + 1 < argc) o.frames = std::atoi(argv[++i]);
        else {
            o.error = "unknown or incomplete option: " + a;
            break;
        }
    }
    return o;
}

}  // namespace pre2::shell
