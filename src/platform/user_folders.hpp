// Where the program keeps and finds things. No filesystem layout is assumed: every function
// can return an empty path (Android and sandboxed systems have no "next to the executable").
#pragma once

#include <filesystem>

namespace pre2::platform {

// The per-user writable folder for settings, saves and logs (created if missing). Empty on
// failure. Needs no SDL_Init.
std::filesystem::path pref_path();

}  // namespace pre2::platform
