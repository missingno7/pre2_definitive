#include "shell/notice.hpp"

#include <algorithm>
#include <span>
#include <vector>

#include <definitive/settings_menu.hpp>
#include <SDL3/SDL_events.h>
#include "shell/app_loop.hpp"

namespace pre2::shell {

namespace {

// Lines of at most `width` characters, broken at spaces where there are any.
std::vector<std::string> wrap(const std::string& text, std::size_t width) {
    std::vector<std::string> lines;
    std::string rest;
    for (std::size_t at = 0; at <= text.size();) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        rest = text.substr(at, end - at);
        while (rest.size() > width) {
            std::size_t cut = rest.rfind(' ', width);
            if (cut == std::string::npos || cut < width / 2) cut = width;
            lines.push_back(rest.substr(0, cut));
            rest = "  " + rest.substr(std::min(rest.size(), rest.find_first_not_of(' ', cut)));
        }
        lines.push_back(rest);
        at = end + 1;
    }
    return lines;
}

}  // namespace

unsigned show_notice(platform::Platform& platform, const std::string& text, unsigned max_frames) {
    constexpr int kWidth = 640, kHeight = 362, kLine = 12;
    def::Canvas8 canvas{&def::font8};
    canvas.resize(kWidth, kHeight);
    canvas.fill({0, 0, kWidth, kHeight}, def::argb(0x1C2230));
    canvas.text(16, 16, "Prehistorik 2 Definitive", def::dialog_colour::kTitle);
    int y = 40;
    for (const std::string& line : wrap(text, (kWidth - 32) / 8)) {
        if (y > kHeight - 40) break;
        canvas.text(16, y, line, def::dialog_colour::kText);
        y += kLine;
    }
    canvas.text(16, kHeight - 20, "Press any button to close", def::dialog_colour::kMuted);
    bool done = false;
    LoopHooks hooks;
    hooks.key = [&](const KeyEvent& k) { done = done || k.down; };
    hooks.pad = [&](const platform::PadEvent& e) { done = done || (e.down && e.control >= def::PadControl::south); };
    hooks.pointer = [&](const platform::PointerEvent& e) { done = done || e.phase == platform::PointerEvent::Phase::down; };
    hooks.menu = [&](const SDL_Event& e, auto, auto) {
        if (e.type != SDL_EVENT_KEY_DOWN || e.key.scancode != SDL_SCANCODE_AC_BACK) return false;
        done = true;
        return true;
    };
    hooks.frame = [&] { return platform::VideoFrame{{kWidth, kHeight, canvas.pixels(), 1.0}}; };
    hooks.done = [&] { return done; };
    return run(platform, hooks, max_frames).frames;
}

}  // namespace pre2::shell
