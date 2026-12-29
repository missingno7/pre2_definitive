// Puts a finished temporary file in the place of the old one.
#pragma once

#include <filesystem>
#include <system_error>

namespace pre2 {

// In one step where the system can do that. The consoles' file systems do not rename onto a file
// that exists: there the old one is removed first, and a power cut between the two leaves `from`.
inline void replace_file(const std::filesystem::path& from, const std::filesystem::path& to, std::error_code& ec) {
#if defined(__vita__) || defined(__SWITCH__)
    std::filesystem::remove(to, ec);
#endif
    std::filesystem::rename(from, to, ec);
}

}  // namespace pre2
