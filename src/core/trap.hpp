// Stops for states outside the compatibility model and for broken native invariants.
// The message identifies the boundary reached. See docs/open-questions.md for the evidence
// behind the bounds.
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
