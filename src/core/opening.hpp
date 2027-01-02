// A transition at any time between two steps of the game. The picture itself stays as it is
// without the transition, so it keeps the player's filter and the density of its art. The black
// that closes over it is a shape, as fine as the display that draws it.
#pragma once

#include <array>

namespace pre2 {

// In pixels of the original from the picture's top left corner.
struct Opening {
    struct Bar {
        double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        bool operator==(const Bar&) const = default;
    };
    std::array<Bar, 2> bars{};            // black
    bool iris = false;                    // black outside of the circle
    double x = 0, y = 0, radius = 0;
    bool operator==(const Opening&) const = default;
};

}  // namespace pre2
