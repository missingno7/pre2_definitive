#include "assets/music.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <utility>

#include "assets/codec.hpp"
#include "assets/error.hpp"

namespace pre2::assets {

namespace {

constexpr std::size_t kSignature = 0x438;      // "M.K.": 31 instruments, else 15
constexpr std::size_t kOrderCount = 128;
constexpr std::size_t kPatternBytes = 1024;    // 64 rows * 4 channels * 4 bytes

struct ModuleLayout {
    std::size_t song_length;   // offset of the song length byte; the orders follow 2 bytes later
    std::size_t patterns;      // offset of the first pattern
};
constexpr ModuleLayout kLayout15{0x1D6, 0x258};
constexpr ModuleLayout kLayout31{0x3B6, 0x43C};

}  // namespace

bool is_playable_module(std::span<const u8> m) {
    static constexpr u8 kMk[4] = {'M', '.', 'K', '.'};
    const bool thirty_one = m.size() >= kLayout31.patterns && std::equal(std::begin(kMk), std::end(kMk), m.begin() + kSignature);
    const ModuleLayout& l = thirty_one ? kLayout31 : kLayout15;
    if (m.size() < l.patterns) return false;
    const std::size_t orders = m[l.song_length];
    if (orders == 0 || orders > kOrderCount) return false;
    const std::span<const u8> played = m.subspan(l.song_length + 2, orders);
    const std::size_t patterns = static_cast<std::size_t>(*std::max_element(played.begin(), played.end())) + 1;
    return l.patterns + patterns * kPatternBytes <= 0xFFFF;
}

std::vector<u8> silent_module() {
    std::vector<u8> m(kLayout31.patterns + kPatternBytes, u8{0});
    m[kLayout31.song_length] = 1;
    m[kSignature] = 'M';
    m[kSignature + 1] = '.';
    m[kSignature + 2] = 'K';
    m[kSignature + 3] = '.';
    return m;
}

MusicFile decode_music(std::span<const u8> file, std::string_view name) {
    MusicFile r;
    try {
        SqzResult d = decode_sqz_any_size(file, name);
        if (is_playable_module(d.bytes)) {
            r.condition = d.bytes.size() == d.declared_size ? MusicCondition::Intact : MusicCondition::Altered;
            r.module = std::move(d.bytes);
            return r;
        }
    } catch (const AssetError&) {
        // the stream itself is broken
    }
    r.condition = MusicCondition::Unusable;
    r.module = silent_module();
    return r;
}

}  // namespace pre2::assets
