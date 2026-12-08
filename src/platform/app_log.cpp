#include "platform/app_log.hpp"

#include <SDL3/SDL.h>


#include <cstdio>
#include <ctime>
#include <iostream>
#include <system_error>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace pre2::platform {

namespace {

// SDL's messages (SDL_Log and SDL's own) join the rest.
void SDLCALL sdl_output(void*, int, SDL_LogPriority priority, const char* message) {
    if (priority >= SDL_LOG_PRIORITY_ERROR) {
        std::cerr << "error: ";
    } else if (priority == SDL_LOG_PRIORITY_WARN) {
        std::cerr << "warning: ";
    }
    std::cerr << message << std::endl;
}

} // namespace

bool connect_terminal() {
#if defined(_WIN32)
    const auto sent_somewhere = [](DWORD which) {
        const HANDLE h = GetStdHandle(which);
        if (h == nullptr || h == INVALID_HANDLE_VALUE) return false;
        const DWORD type = GetFileType(h);
        return type == FILE_TYPE_DISK || type == FILE_TYPE_PIPE;
    };
    if (sent_somewhere(STD_OUTPUT_HANDLE) || sent_somewhere(STD_ERROR_HANDLE)) return true;
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return false;
    FILE* reopened = nullptr;
    (void)freopen_s(&reopened, "CONOUT$", "w", stdout);
    (void)freopen_s(&reopened, "CONOUT$", "w", stderr);
    std::cout.clear();
    std::cerr.clear();
    return true;
#else
    return true;
#endif
}

AppLog::AppLog(bool terminal)
    : terminal_(terminal),
      out_(this, terminal ? std::cout.rdbuf() : nullptr),
      err_(this, terminal ? std::cerr.rdbuf() : nullptr) {
    old_out_ = std::cout.rdbuf(&out_);
    old_err_ = std::cerr.rdbuf(&err_);
    SDL_SetLogOutputFunction(&sdl_output, nullptr);
}

AppLog::~AppLog() {
    std::cout.flush();
    std::cerr.flush();
    std::cout.rdbuf(old_out_);
    std::cerr.rdbuf(old_err_);
}

void AppLog::open(const std::filesystem::path& folder) {
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    path_ = folder / "pre2.log";
    const std::filesystem::path old = folder / "pre2.old.log";
    if (std::filesystem::exists(path_, ec)) {
        std::filesystem::remove(old, ec);
        std::filesystem::rename(path_, old, ec);
    }
    file_.open(path_, std::ios::binary | std::ios::trunc);
    if (!file_) {
        path_.clear();
        return;
    }
    char when[32] = {};
    const std::time_t now = std::time(nullptr);
    if (const std::tm* local = std::localtime(&now)) std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", local);
    file_ << "Prehistorik 2 Definitive log, " << when
          << '\n';
    file_.flush();
}

int AppLog::Tee::overflow(int c) {
    if (c == traits_type::eof()) return traits_type::not_eof(c);
    const char ch = traits_type::to_char_type(c);
    xsputn(&ch, 1);
    return c;
}

std::streamsize AppLog::Tee::xsputn(const char* s, std::streamsize n) {
    if (terminal_) terminal_->sputn(s, n);
    log_->write(s, n);
    return n;
}

int AppLog::Tee::sync() {
    if (terminal_) terminal_->pubsync();
    log_->flush();
    return 0;
}

void AppLog::write(const char* s, std::streamsize n) {
    if (!file_.is_open() || full_) return;
    if (written_ + std::uintmax_t(n) > kRunLimit) {
        full_ = true;
        file_ << "\n[log stopped at 1 MB]\n";
        file_.flush();
        return;
    }
    file_.write(s, n);
    written_ += std::uintmax_t(n);
}

void AppLog::flush() {
    if (file_.is_open()) file_.flush();
}

void show_fatal_error(const AppLog& log, const std::string& what) {
    if (log.terminal()) return;
    std::string text = "Prehistorik 2 Definitive stopped:\n\n" + what;
    if (!log.path().empty()) text += "\n\nDetails are in\n" + log.path().string();
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Prehistorik 2 Definitive", text.c_str(), nullptr);
}

} // namespace pre2::platform
