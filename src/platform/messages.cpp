#include "platform/messages.hpp"

#include <SDL3/SDL.h>
#include <cstdarg>
#include <cstdio>
#include <iostream>

namespace pre2::platform {

void show_fatal_error(const def::sdl::RunLog& log, const std::string& what) {
    if (log.terminal()) return;
    std::string text = "Prehistorik 2 Definitive stopped:\n\n" + what;
    if (!log.path().empty()) text += "\n\nDetails are in\n" + log.path().string();
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Prehistorik 2 Definitive", text.c_str(), nullptr);
}

namespace {

std::string format_text(const char* format, std::va_list args) {
    std::va_list measure;
    va_copy(measure, args);
    const int n = std::vsnprintf(nullptr, 0, format, measure);
    va_end(measure);
    if (n <= 0) return {};
    std::string text(static_cast<std::size_t>(n) + 1, '\0');
    std::vsnprintf(text.data(), text.size(), format, args);
    text.resize(static_cast<std::size_t>(n));
    return text;
}

} // namespace

void print_out(const char* format, ...) {
    std::va_list args;
    va_start(args, format);
    std::cout << format_text(format, args);
    va_end(args);
}

void print_err(const char* format, ...) {
    std::va_list args;
    va_start(args, format);
    std::cerr << format_text(format, args) << std::flush;
    va_end(args);
}

} // namespace pre2::platform
