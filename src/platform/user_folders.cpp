#include "platform/user_folders.hpp"

#include <SDL3/SDL.h>

#include <string>

namespace pre2::platform {

namespace {

// SDL returns UTF-8 whatever the system encoding is.
std::filesystem::path from_utf8(const char* s) {
    if (s == nullptr) return {};
    const std::u8string u(reinterpret_cast<const char8_t*>(s));
    return std::filesystem::path(u);
}

}  // namespace

std::filesystem::path pref_path() {
    char* p = SDL_GetPrefPath("Prehistorik2Definitive", "Prehistorik2");
    if (p == nullptr) {
        SDL_ClearError();
        return {};
    }
    std::filesystem::path r = from_utf8(p);
    SDL_free(p);
    return r.has_filename() ? r : r.parent_path();
}

std::filesystem::path base_path() {
#if defined(__ANDROID__)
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
