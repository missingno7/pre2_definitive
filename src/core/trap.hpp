// Traps for paths the original cannot survive or that no shipped data reaches.
//
// A few routines of the original fault, hang or read memory the game does not own when given
// inputs the specification shows to be unreachable in play. Those paths are not given invented
// behaviour: they stop the program with a message naming the path, so a wrong assumption about
// reachability is found instead of hidden.
#pragma once

#include <stdexcept>

namespace pre2 {

struct UnreachableQuirk : std::logic_error {
    using std::logic_error::logic_error;
};

[[noreturn]] inline void unreachable_quirk(const char* what) {
    throw UnreachableQuirk(what);
}

}  // namespace pre2
