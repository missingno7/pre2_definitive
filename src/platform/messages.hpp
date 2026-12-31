#pragma once

#include <definitive/sdl_run_log.hpp>

namespace pre2::platform {

// A fatal error nobody would otherwise see: a message box naming the log.
void show_fatal_error(const def::sdl::RunLog& log, const std::string& what);

// printf-style text to std::cout / std::cerr (print_err also flushes), so that the program's
// messages go where RunLog sends those streams: the terminal, the log file, the system log.
#if defined(__MINGW32__) && !defined(__clang__)
#define PRE2_PRINTF_LIKE __attribute__((format(gnu_printf, 1, 2)))   // C99 conversions, not msvcrt's
#elif defined(__GNUC__)
#define PRE2_PRINTF_LIKE __attribute__((format(printf, 1, 2)))
#else
#define PRE2_PRINTF_LIKE
#endif
void print_out(const char* format, ...) PRE2_PRINTF_LIKE;
void print_err(const char* format, ...) PRE2_PRINTF_LIKE;
#undef PRE2_PRINTF_LIKE

} // namespace pre2::platform
