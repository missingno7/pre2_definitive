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
// The header: the song name, then per instrument its name and four big-endian words (length,
// finetune and volume, loop start, loop length), then the song length, the restart byte, the
// order table and (31 instruments) the signature.
constexpr std::size_t kSongNameBytes = 20;
constexpr std::size_t kInstrumentNameBytes = 22;
constexpr std::size_t kInstrumentWordsBytes = 8;
constexpr std::size_t kSignatureAt = 0x438;        // "M.K." marks 31 instruments
constexpr u16 kSignatureMK[2] = {0x2E4D, 0x2E4B};  // "M." "K." as little-endian words
constexpr std::size_t kSignatureBytes = 4;

u16 swap16(u16 w) { return static_cast<u16>((w << 8) | (w >> 8)); }

}  // namespace

u8 Module::order_byte(u16 position) const {
    if (position < kOrderTableSize) return orders_[position];
    const std::size_t past = static_cast<std::size_t>(position) - kOrderTableSize;   // as core::pattern_at_order
    return past < std::size(reference::kAfterOrderTable) ? reference::kAfterOrderTable[past] : u8{0};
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

    const bool thirty_one = word(kSignatureAt) == kSignatureMK[0] && word(kSignatureAt + 2) == kSignatureMK[1];
    const std::size_t count = thirty_one ? 31 : 15;
    if (decoded.size() < (thirty_one ? kHeader31 : kHeader15)) throw std::invalid_argument("module: file shorter than its header");

    std::size_t at = kSongNameBytes;
    instruments_.resize(count);
    for (ModuleInstrument& in : instruments_) {
        at += kInstrumentNameBytes;
        in.length = static_cast<u16>(swap16(word(at)) << 1);
        in.volume = swap16(word(at + 2));
        in.loop_start = static_cast<u16>(swap16(word(at + 4)) << 1);
        in.loop_length = static_cast<u16>(swap16(word(at + 6)) << 1);
        at += kInstrumentWordsBytes;
    }
    song_length_ = image_byte(at);
    at += 2;   // the length and the restart byte
    for (std::size_t k = 0; k < kOrderTableSize; ++k) orders_[k] = image_byte(at + k);
    at += kOrderTableSize;
    if (thirty_one) at += kSignatureBytes;
    pattern_data_offset_ = static_cast<u16>(at);

    if (song_length_ == 0) throw std::invalid_argument("module: song length 0");
    u8 highest = 0;
    for (u16 i = 0; i < song_length_; ++i) highest = std::max(highest, order_byte(i));
    if (highest == 255) throw std::invalid_argument("module: pattern index 255 in the played orders");
    pattern_count_ = static_cast<u8>(highest + 1);
    const std::size_t pattern_end = at + static_cast<std::size_t>(pattern_count_) * kPatternBytes;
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
        const u16 first_word = word(p);
        if (first_word == 0) continue;
        // The period is big-endian in the low nibble of the first byte and the second byte.
        const u16 key = static_cast<u16>(((first_word & 0x0F) << 8) | (first_word >> 8));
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
