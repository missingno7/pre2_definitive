#include "assets/types.hpp"

namespace pre2::assets {

Palette palette_from_dac(std::span<const u8> bytes, std::size_t count) {
    Palette p(count);
    for (std::size_t i = 0; i < count && 3 * i + 2 < bytes.size(); ++i) {
        p[i] = Rgb6{bytes[3 * i], bytes[3 * i + 1], bytes[3 * i + 2]};
    }
    return p;
}

}  // namespace pre2::assets
