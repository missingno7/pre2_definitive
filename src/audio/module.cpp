#include "audio/module.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

#include "audio/core/reference_data.hpp"

namespace pre2::audio {

namespace {

constexpr std::size_t kLoaderWindow = 0x105B0;     // bytes the original's loader copies
constexpr std::size_t kImageLimit = 0x50000;       // the original's module allocation
constexpr std::size_t kHeader15 = 0x258;           // pattern data offset of a 15-instrument module
constexpr std::size_t kHeader31 = 0x43C;           // ... of a 31-instrument module
constexpr std::size_t kNoteIndexCount = 36;        // 0x24: the loader's search length
constexpr std::size_t kPatternBytes = 1024;        // 64 rows * 4 channels * 4 bytes

u16 swap16(u16 w) { return static_cast<u16>((w << 8) | (w >> 8)); }

// DATA:0E47h onwards in the original: what an order position beyond the 128-byte table reads.
// The vector table of the program image (32 bytes), 14 zero bytes, the period table (35 words)
// and the step table (37 words). Further bytes are other tables of the original and read as 0
// here; no shipped song gets that far.
const std::vector<u8>& order_overrun() {
    static const std::vector<u8> table = [] {
        std::vector<u8> t;
        for (u8 b : reference::kAfterOrderTable) t.push_back(b);
        while (t.size() < 0xE75 - 0xE47) t.push_back(0);
        for (u16 p : reference::kPeriods) {
            t.push_back(static_cast<u8>(p));
            t.push_back(static_cast<u8>(p >> 8));
        }
        for (u16 s : reference::kSteps) {
            t.push_back(static_cast<u8>(s));
            t.push_back(static_cast<u8>(s >> 8));
        }
        return t;
    }();
    return table;
}

}  // namespace

u8 Module::order_byte(u16 position) const {
    if (position < kOrderTableSize) return orders_[position];
    const std::vector<u8>& over = order_overrun();
    const std::size_t j = static_cast<std::size_t>(position) - kOrderTableSize;
    return j < over.size() ? over[j] : u8{0};
}

ModuleCell Module::cell(u8 pattern, u16 offset) const {
    const std::size_t base = static_cast<std::size_t>(pattern) * kPatternBytes;
    auto word = [&](u16 off) {
        return static_cast<u16>(image_byte(base + off) | (image_byte(base + static_cast<u16>(off + 1)) << 8));
    };
    return {word(offset), word(static_cast<u16>(offset + 2))};
}

Module::Module(std::span<const u8> decoded) {
    if (decoded.size() < kHeader15) throw std::invalid_argument("module: file shorter than its header");
    image_.assign(decoded.begin(), decoded.begin() + static_cast<std::ptrdiff_t>(std::min(decoded.size(), kLoaderWindow)));
    auto word = [&](std::size_t i) { return static_cast<u16>(image_byte(i) | (image_byte(i + 1) << 8)); };

    const bool thirty_one = word(0x438) == 0x2E4D && word(0x43A) == 0x2E4B;   // "M.K."
    const std::size_t count = thirty_one ? 31 : 15;
    if (decoded.size() < (thirty_one ? kHeader31 : kHeader15)) throw std::invalid_argument("module: file shorter than its header");

    std::size_t si = 0x14;
    instruments_.resize(count);
    for (ModuleInstrument& in : instruments_) {
        si += 0x16;   // the name
        in.length = static_cast<u16>(swap16(word(si)) << 1);
        in.volume = swap16(word(si + 2));
        in.loop_start = static_cast<u16>(swap16(word(si + 4)) << 1);
        in.loop_length = static_cast<u16>(swap16(word(si + 6)) << 1);
        si += 8;
    }
    song_length_ = image_byte(si);
    si += 2;   // the length and the restart byte
    for (std::size_t k = 0; k < kOrderTableSize; ++k) orders_[k] = image_byte(si + k);
    si += kOrderTableSize;
    if (thirty_one) si += 4;   // the signature
    pattern_data_offset_ = static_cast<u16>(si);

    if (song_length_ == 0) throw std::invalid_argument("module: song length 0");
    u8 highest = 0;
    for (u16 i = 0; i < song_length_; ++i) highest = std::max(highest, order_byte(i));
    if (highest == 255) throw std::invalid_argument("module: pattern index 255 in the played orders");
    pattern_count_ = static_cast<u8>(highest + 1);
    const std::size_t pattern_end = si + static_cast<std::size_t>(pattern_count_) * kPatternBytes;
    if (pattern_end > 0xFFFF) throw std::invalid_argument("module: more patterns than the loader's 16-bit cell walk covers");

    // Sample data follows the patterns, back to back. The bytes are taken raw (the faithful
    // loader rescales them to 6 bits in place; here only the flat image is rescaled, because
    // cells read past the patterns see it).
    std::size_t offset = pattern_end;
    for (ModuleInstrument& in : instruments_) {
        in.offset = static_cast<u32>(offset);
        in.data.resize(in.length);
        for (std::size_t i = 0; i < in.length; ++i)
            in.data[i] = static_cast<float>(static_cast<i8>(image_byte(offset + i))) / 128.0f;
        offset += in.length;
    }
    if (offset > image_.size() && offset <= kImageLimit) image_.resize(offset, 0);
    for (const ModuleInstrument& in : instruments_) {
        for (std::size_t i = 0; i < in.length && in.offset + i < image_.size(); ++i) {
            u8& b = image_[in.offset + i];
            b = static_cast<u8>(static_cast<u8>(b + 0x80) >> 2);
        }
    }

    // The note index of every cell's period.
    for (std::size_t i = 0; i < static_cast<std::size_t>(pattern_count_) * 256; ++i) {
        const std::size_t p = pattern_data_offset_ + i * 4;
        const u16 w = word(p);
        if (w == 0) continue;
        const u16 key = static_cast<u16>(((w & 0x0F) << 8) | (w >> 8));
        std::size_t index = kNoteIndexCount;
        for (std::size_t n = 0; n < std::size(reference::kPeriods); ++n) {
            if (reference::kPeriods[n] == key) {
                index = n + 1;
                break;
            }
        }
        if (p + 1 >= image_.size()) image_.resize(p + 2, 0);
        image_[p] = static_cast<u8>(index);
        image_[p + 1] = static_cast<u8>(index >> 8);
    }
}

}  // namespace pre2::audio
