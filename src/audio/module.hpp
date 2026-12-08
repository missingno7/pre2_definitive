// Module: a Prehistorik 2 music file (.TRK, a ProTracker module) parsed into typed data, the
// way the original's loader derives it (ActivateResourceSlot's module rebuild; the reused C of
// core/audio_assets.c is the reference). Used by the enhanced engine; the faithful engine keeps
// its own byte image.
//
// What the loader makes of the file, and what is kept here:
//  - 15 instruments, or 31 when the signature at 438h reads "M.K.". Length, loop start and loop
//    length are the file's words times two. The "volume" is the finetune byte and the volume
//    byte read as one word (finetune << 8 | volume), exactly as the loader does.
//  - the song length byte and the 128-byte order table. The pattern count is the highest
//    pattern index in the first `song length` orders, plus one.
//  - every pattern cell's first word (the period) is replaced by the note index of the
//    original's own period table (1..36; 36 for a period that is not in the table, and for a
//    cell that has only an instrument number in its first byte). The instrument number's high
//    bit, which lives in that first byte, is lost with it, so instruments 16..31 cannot be
//    addressed (they play as number & 15).
//  - the cells are read through a flat image of the module, as the original reads them: a
//    pattern index at or beyond the pattern count, or a row beyond 63, reads whatever follows
//    (sample data, then zeros). Bytes the loader never wrote read as zero.
#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <vector>

#include "core/int.hpp"

namespace pre2::audio {

struct ModuleInstrument {
    u16 length = 0;        // bytes of sample data
    u16 volume = 0;        // finetune << 8 | volume, as the loader derives it (normally 0..64)
    u16 loop_start = 0;    // bytes
    u16 loop_length = 0;   // bytes; <= 2 means one-shot
    u32 offset = 0;        // of the data in the module image
    std::vector<float> data;   // `length` samples, signed 8-bit / 128 (bytes beyond the file are 0)
};

// One pattern cell as the sequencer reads it: the note word (the note index 0..36, or the raw
// word for cells read past the patterns) and the word that carries instrument, effect, parameter.
struct ModuleCell {
    u16 note_word = 0;
    u16 effect_word = 0;
};

class Module {
public:
    static constexpr std::size_t kOrderTableSize = 128;
    static constexpr std::size_t kMaxChannels = 4;

    // Throws std::invalid_argument for a file the loader's derivation cannot describe: shorter
    // than its header, a song length of 0, or a pattern index of 255 in the first `song length`
    // orders (the original's pattern count then wraps to 0).
    explicit Module(std::span<const u8> decoded);

    std::size_t instrument_count() const { return instruments_.size(); }
    const ModuleInstrument& instrument(std::size_t index) const { return instruments_[index]; }
    u8 song_length() const { return song_length_; }
    u8 pattern_count() const { return pattern_count_; }
    u16 pattern_data_offset() const { return pattern_data_offset_; }

    // The byte at order position `position`, not range checked as in the original: positions
    // 128 and up read the bytes that follow the order table in the original's data (the vector
    // table of the program image, then its period and step tables, then zeros).
    u8 order_byte(u16 position) const;

    // The cell whose first word is at `offset` within pattern `pattern` (offset = row * 16 +
    // channel * 4 + pattern data offset, 16-bit wrapped as the original computes it).
    ModuleCell cell(u8 pattern, u16 offset) const;

private:
    u8 image_byte(std::size_t index) const { return index < image_.size() ? image_[index] : u8{0}; }

    std::vector<ModuleInstrument> instruments_;
    u8 song_length_ = 0;
    u8 pattern_count_ = 0;
    u16 pattern_data_offset_ = 0;
    std::array<u8, kOrderTableSize> orders_{};
    std::vector<u8> image_;   // the module as the loader leaves it, from the file's first byte
};

}  // namespace pre2::audio
