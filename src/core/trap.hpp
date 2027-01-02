// Stops the game with a message where its rules do not know how to go on. The game's own data never
// leads there; changed level data can.
#pragma once

#include <stdexcept>

namespace pre2 {

[[noreturn]] inline void unsupported(const char* what) { throw std::logic_error(what); }

}  // namespace pre2
