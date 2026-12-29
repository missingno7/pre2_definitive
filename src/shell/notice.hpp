// A page of text on the whole screen, for systems without message boxes that can be relied on (the
// consoles): what is wrong and where the game files go.
#pragma once

#include <string>

#include "platform/platform.hpp"

namespace pre2::shell {

// Shows `text` until a button, a key or a touch (or `max_frames` pictures, 0: no limit). The number
// of pictures shown.
unsigned show_notice(platform::Platform& platform, const std::string& text, unsigned max_frames = 0);

}  // namespace pre2::shell
