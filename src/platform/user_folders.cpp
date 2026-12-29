#include "platform/user_folders.hpp"

#include <SDL3/SDL.h>

#include <string>
#include <system_error>

namespace pre2::platform {

namespace {

// SDL returns UTF-8 whatever the system encoding is.
[[maybe_unused]] std::filesystem::path from_utf8(const char* s) {
    if (s == nullptr) return {};
    const std::u8string u(reinterpret_cast<const char8_t*>(s));
    return std::filesystem::path(u);
}

}  // namespace

std::filesystem::path pref_path() {
#if defined(__vita__) || defined(__SWITCH__)
    // One folder that a player finds with any file manager: settings, log, and gamedata for the
    // game files, made at the first start so that it is plain where they go.
#if defined(__vita__)
    const std::filesystem::path r = "ux0:data/pre2_definitive";
#else
    const std::filesystem::path r = "sdmc:/switch/pre2_definitive";
#endif
    std::error_code ec;
    std::filesystem::create_directories(r / "gamedata", ec);
    return r;
#else
    char* p = SDL_GetPrefPath("Prehistorik2Definitive", "Prehistorik2");
    if (p == nullptr) {
        SDL_ClearError();
        return {};
    }
    std::filesystem::path r = from_utf8(p);
    SDL_free(p);
    return r.has_filename() ? r : r.parent_path();
#endif
}

std::filesystem::path base_path() {
#if defined(__ANDROID__) || defined(__vita__) || defined(__SWITCH__)
    return {};
#else
    const char* p = SDL_GetBasePath();
    if (p == nullptr) {
        SDL_ClearError();
        return {};
    }
    std::filesystem::path r = from_utf8(p);
    return r.has_filename() ? r : r.parent_path();
#endif
}

std::filesystem::path external_storage_path() {
#if defined(__ANDROID__)
    const char* p = SDL_GetAndroidExternalStoragePath();
    if (p == nullptr) {
        SDL_ClearError();
        return {};
    }
    return from_utf8(p);
#else
    return {};
#endif
}

}  // namespace pre2::platform
