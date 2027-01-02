// The module loader and the effect bank conversion. Original: PageInResource and the module part
// of ActivateResourceSlot; the SB branch of InitSoundDevices (src/MODULE1.ASM; native/
// audio_assets.c of the reconstruction). The module is transformed in place, as the original
// does: sample bytes are rescaled and pattern periods become note indices.
#include <algorithm>
#include <cstring>
#include <vector>

#include "audio/core/core.hpp"
#include "audio/core/reference_data.hpp"

namespace pre2::audio::core {

namespace {

constexpr u16 kFirstInstrumentHeader = 0x14;   // after the 20-byte title
constexpr u16 kInstrumentNameBytes = 22;
constexpr u16 kSignatureOffset = 0x438;         // "M.K." in a module of 31 instruments
constexpr unsigned kCellsPerPattern = 256;      // 64 rows of 4 channels
constexpr unsigned kNoteNotFound = 36;          // see reference::kPeriods

// A sample byte, signed 8-bit, as the mixer reads it: unsigned 0..63.
constexpr u8 convert_sample(u8 b) { return static_cast<u8>(static_cast<u8>(b + 0x80) >> 2); }

// The module header is big-endian; lengths and loop points are in words.
u16 big_endian_word(const State& s, u16 at) {
    return static_cast<u16>(s.module[at] << 8 | s.module[static_cast<u16>(at + 1)]);
}

u8 window_byte(const State& s, u16 paragraph, u16 offset) {
    const u32 at = static_cast<u32>(paragraph) * 16 + offset;
    return at < s.module.size() ? s.module[at] : u8{0};
}

void set_window_byte(State& s, u16 paragraph, u16 offset, u8 v) {
    const u32 at = static_cast<u32>(paragraph) * 16 + offset;
    if (at < s.module.size()) s.module[at] = v;
}

// The note index of a period: its 1-based position in the period table, or 36. The original
// searches 36 words, the 35 periods and the step table's first word (113, which is B-3's
// period); a match there gives 36 as well, so the 36th word does not matter.
u16 note_of_period(u16 period) {
    for (unsigned i = 0; i < std::size(reference::kPeriods); ++i)
        if (reference::kPeriods[i] == period) return static_cast<u16>(i + 1);
    return kNoteNotFound;
}

}  // namespace

bool load_effect_bank(State& s, std::span<const u8> bank) {
    const std::size_t allocation = (bank.size() / 16 + 1) * 16;
    if (allocation > s.effect_bank.size()) return false;
    std::copy(bank.begin(), bank.end(), s.effect_bank.begin());
    for (std::size_t i = 0; i < allocation; ++i) s.effect_bank[i] = convert_sample(s.effect_bank[i]);
    return true;
}

void start_effect(State& s, u16 id) {
    if (id >= kSfxCount) return;
    u16 start = 0;
    for (unsigned i = 0; i < id; ++i) start = static_cast<u16>(start + kSfxLengths[i]);
    s.effect = {start, kSfxLengths[id]};
}

void load_song(State& s, std::span<const u8> decoded, std::span<const u8> packed, std::span<const u8, kTailBytes> tail) {
    // PageInResource copies a fixed window: the decoded module (truncated to the window), then,
    // from the next paragraph, the SQZ decoder's input (the file after its 17-byte header); the
    // rest of the window is 0. The window's bytes past the copy keep the previous module's image.
    {
        std::vector<u8> page(kLoaderCopyBytes, u8{0});
        std::copy_n(decoded.begin(), std::min<std::size_t>(decoded.size(), kLoaderCopyBytes), page.begin());
        const std::size_t input_at = (decoded.size() / 16 + 1) * 16;
        if (input_at < kLoaderCopyBytes && packed.size() > 17) {
            const std::size_t n = std::min(packed.size() - 17, kLoaderCopyBytes - input_at);
            std::copy_n(packed.begin() + 17, n, page.begin() + static_cast<std::ptrdiff_t>(input_at));
        }
        std::copy(page.begin(), page.end(), s.module.begin());
    }

    // Instrument headers: 31 with the M.K. signature, else 15.
    Song& song = s.song;
    const bool signature = s.module[kSignatureOffset] == 'M' && s.module[kSignatureOffset + 1] == '.' &&
                           s.module[kSignatureOffset + 2] == 'K' && s.module[kSignatureOffset + 3] == '.';
    song.instrument_count = signature ? u8{31} : u8{15};
    u16 at = kFirstInstrumentHeader;
    for (unsigned i = 0; i < song.instrument_count; ++i) {
        Instrument& r = s.instruments[i];
        at = static_cast<u16>(at + kInstrumentNameBytes);
        r.length = static_cast<u16>(big_endian_word(s, at) << 1);
        // The original takes the finetune byte with the volume. No song has one.
        r.volume = std::min<u16>(big_endian_word(s, static_cast<u16>(at + 2)), kFullVolume);
        r.loop_start = static_cast<u16>(big_endian_word(s, static_cast<u16>(at + 4)) << 1);
        r.loop_length = static_cast<u16>(big_endian_word(s, static_cast<u16>(at + 6)) << 1);
        at = static_cast<u16>(at + 8);
    }

    // Song length, the restart byte (ignored), the order table, the signature.
    song.length = s.module[at];
    at = static_cast<u16>(at + 2);
    std::copy_n(s.module.begin() + at, kOrderTableBytes, song.orders.begin());
    at = static_cast<u16>(at + kOrderTableBytes);
    if (signature) at = static_cast<u16>(at + 4);
    // One more than the highest pattern that is played.
    const auto played = std::span(song.orders).first(std::clamp<std::size_t>(song.length, 1, kOrderTableBytes));
    song.pattern_count = static_cast<u8>(*std::ranges::max_element(played) + 1);
    song.pattern_data_offset = at;

    // The samples follow the patterns, in instrument order. Each gets a paragraph and an offset
    // 0..15 in it, and its bytes are converted for the mixer.
    u16 paragraph = static_cast<u16>(song.pattern_count << 6);
    u16 offset = at;
    for (unsigned i = 0; i < song.instrument_count; ++i) {
        Instrument& r = s.instruments[i];
        paragraph = static_cast<u16>(paragraph + (offset >> 4));
        offset &= 0x0Fu;
        r.sample_offset = offset;
        r.sample_paragraph = paragraph;
        for (u16 k = 0, b = offset; k != r.length; ++k, b = static_cast<u16>(b + 1))
            set_window_byte(s, paragraph, b, convert_sample(window_byte(s, paragraph, b)));
        offset = static_cast<u16>(offset + r.length);
    }

    // The sixteen bytes after the last sample: the window's stale padding (see
    // reference::kSongTails), an input here.
    const u32 tail_at = static_cast<u32>(paragraph) * 16 + offset;
    if (tail_at != 0 && tail_at + kTailBytes <= s.module.size())
        std::copy(tail.begin(), tail.end(), s.module.begin() + tail_at);

    // Every cell's period becomes a note index (16-bit offsets in the window's first segment;
    // a pattern count of 0 converts 65536 cells).
    u16 cell = song.pattern_data_offset;
    const u32 cells = song.pattern_count != 0 ? song.pattern_count * kCellsPerPattern : 0x10000u;
    for (u32 n = 0; n < cells; ++n, cell = static_cast<u16>(cell + 4)) {
        const u8 high = s.module[cell];
        const u8 low = s.module[static_cast<u16>(cell + 1)];
        if ((high | low) == 0) continue;
        const u16 note = note_of_period(static_cast<u16>((high & 0x0Fu) << 8 | low));
        s.module[cell] = static_cast<u8>(note);
        s.module[static_cast<u16>(cell + 1)] = 0;
    }

    // The song starts: order 0, row 0, speed 6, every channel silent and cleared.
    song.order = 0;
    song.row = 0;
    song.ticks_left = 1;
    song.speed = 6;
    for (Channel& c : s.channels) c = Channel{.position = kNotPlaying};
}

}  // namespace pre2::audio::core
