// Where the program keeps and finds things. No filesystem layout is assumed: every function
// can return an empty path (Android and sandboxed systems have no "next to the executable").
#pragma once

#include <filesystem>

namespace pre2::platform {

// The per-user writable folder for settings, saves and logs (created if missing). Empty on
// failure. Needs no SDL_Init.
std::filesystem::path pref_path();

// The folder holding the executable (read-only, with a trailing separator removed). Empty when
// unknown (Android: assets live in the APK).
std::filesystem::path base_path();

// Android: the app-specific external storage (reachable by USB and file managers without
// permissions; a good place for user-supplied game files). Empty elsewhere.
std::filesystem::path external_storage_path();

}  // namespace pre2::platform
