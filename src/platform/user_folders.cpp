#include "platform/user_folders.hpp"

#include <definitive/sdl_paths.hpp>

#include <string>
#include <system_error>

namespace pre2::platform {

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
    return def::sdl::preferences("Prehistorik2Definitive", "Prehistorik2");
#endif
}

std::filesystem::path base_path() {
#if defined(__ANDROID__) || defined(__vita__) || defined(__SWITCH__)
    return {};
#else
    return def::sdl::directory(SDL_GetBasePath());
#endif
}

std::filesystem::path external_storage_path() {
#if defined(__ANDROID__)
    return def::sdl::directory(SDL_GetAndroidExternalStoragePath());
#else
    return {};
#endif
}

}  // namespace pre2::platform
