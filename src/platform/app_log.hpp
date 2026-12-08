// Where the game's messages go. On Windows the game is a window app with no
// console of its own: started from a terminal it prints there, redirected it
// writes where it was sent, and every run also keeps a log in the user data
// folder (this run's and the one before, each capped), so nothing grows
// without end.
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <streambuf>
#include <string>

namespace pre2::platform {

// Connects the standard streams to whoever started the game: a pipe or a
// file it was redirected to, else the terminal it was started from. Returns
// false when nobody sees them (started from Explorer or a shortcut; always
// on Android, where an app has no terminal).
bool connect_terminal();

// std::cout and std::cerr go both to the terminal (when there is one) and
// to the log file (once it is open); on Android also, line by line, to the
// system log (logcat). SDL's messages (SDL_Log and SDL's own) join them.
class AppLog {
public:
    static constexpr std::uintmax_t kRunLimit = 1024 * 1024;  // bytes per run

    explicit AppLog(bool terminal);
    ~AppLog();

    AppLog(const AppLog&) = delete;
    AppLog& operator=(const AppLog&) = delete;

    bool terminal() const { return terminal_; }
    const std::filesystem::path& path() const { return path_; }

    // pre2.log in `folder`; the previous run's becomes pre2.old.log
    // (the one before that is dropped).
    void open(const std::filesystem::path& folder);

private:
    class Tee : public std::streambuf {
    public:
        Tee(AppLog* log, std::streambuf* terminal) : log_(log), terminal_(terminal) {}

    protected:
        int overflow(int c) override;
        std::streamsize xsputn(const char* s, std::streamsize n) override;
        int sync() override;

    private:
        AppLog* log_;
        std::streambuf* terminal_;
    };

    void write(const char* s, std::streamsize n);
    void flush();

    bool terminal_;
    Tee out_, err_;
    std::streambuf* old_out_ = nullptr;
    std::streambuf* old_err_ = nullptr;
    std::ofstream file_;
    std::filesystem::path path_;
    std::uintmax_t written_ = 0;
    bool full_ = false;
    std::string line_;   // Android: the unfinished line for the system log
};

// A fatal error nobody would otherwise see: a message box naming the log.
void show_fatal_error(const AppLog& log, const std::string& what);

// printf-style text to std::cout / std::cerr (print_err also flushes), so that the program's
// messages go where AppLog sends those streams: the terminal, the log file, the system log.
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
