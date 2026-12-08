// A minimal PNG writer (stored deflate, RGB) for the self-test's screenshot.
#pragma once

#include <span>
#include <string>

#include "core/int.hpp"

namespace pre2::shell {

// `xrgb`: width * height pixels 0x??RRGGBB, row-major. False when the file cannot be written.
bool write_png(const std::string& path, int width, int height, std::span<const u32> xrgb);

}  // namespace pre2::shell
