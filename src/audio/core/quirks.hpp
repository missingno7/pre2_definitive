// The places where the original's sound driver reads or writes outside the record it means.
// Each is one function: what the original does there, whether the shipped music reaches it, and
// how the engine reproduces it. tests/audio/faithful_quirks_test.cpp checks each against the
// original's memory layout (data_segment.hpp).
//
// Reached by the shipped music (every song rendered with effects, see the test):
//  - scaled_sample: a sample byte of 64 or more (read past a sample's end) scales through the
//    next volume row, or at volume 64 through the bytes after the volume table (CODE, PRESENTA,
//    MINES, KOOL, BOULA);
//  - pattern_at_order: BOULA's B80 plays order 128, past the order table;
//  - store_loop_end_at_instrument_index: every loop that wraps inside a block (PRES, PRESENTA,
//    GLACE, MYSTERY).
// Not reached (only a damaged module or an effect number past the table): a note above 36, a
// volume above 40h, an order past 159, a song length of 0 or above 128, effect numbers of 11 and
// more. Those read the original's data segment as the engine reconstructs it (data_segment.hpp):
// the same bytes the original would read, as far as the original's memory is modelled.
#pragma once

#include <array>

#include "audio/core/reference_data.hpp"
#include "audio/core/state.hpp"

namespace pre2::audio::core {

// Original: the volume table built at the Sound Blaster set-up, 65 rows (volume 0..64) of 64
// converted sample values: row v, column s holds v * s / 64. The 0C0h bytes after it in the
// program image follow it here, because the mixer reads them (scaled_sample).
inline constexpr unsigned kVolumeRows = 65;
inline constexpr unsigned kVolumeTableBytes = kVolumeRows * 64;
inline constexpr std::array<u8, kVolumeTableBytes + sizeof reference::kAfterVolumeTable> kVolumeTable = [] {
    std::array<u8, kVolumeTableBytes + sizeof reference::kAfterVolumeTable> t{};
    for (unsigned v = 0; v < kVolumeRows; ++v)
        for (unsigned s = 0; s < 64; ++s) t[v * 64 + s] = static_cast<u8>(v * s / 64);
    for (unsigned i = 0; i < sizeof reference::kAfterVolumeTable; ++i)
        t[kVolumeTableBytes + i] = reference::kAfterVolumeTable[i];
    return t;
}();

// A sample byte at a channel volume, as the mixer adds it to the output. Original: MixChannel's
// XLAT, which indexes the table at volume * 64 + byte without a check. Converted sample bytes are
// 0..63; the mixer also reads the byte after a sample's end (its limit is inclusive), which can
// be the next sample's first byte or the module's stale tail, unconverted: then the index runs
// into the next row (volume v, byte s >= 64 reads row v + s / 64) or, at volume 64, into the
// bytes after the table. A volume above 64 (only a damaged module: the header's finetune byte
// is kept in the volume word) wraps anywhere in the original's data segment.
// The mixer calls this for every output byte of every channel, so the table read is inline and
// only a volume past the table (a damaged module) takes the call.
u8 scaled_sample_past_table(const State& s, u16 volume, u8 sample);
inline u8 scaled_sample(const State& s, u16 volume, u8 sample) {
    if (volume < kVolumeRows) [[likely]] return kVolumeTable[volume * 64u + sample];
    return scaled_sample_past_table(s, volume, sample);
}

// The pattern number at an order position. Original: TrackerTick's order read, unchecked. Past
// the 128-byte table it reads what follows it in the original's data segment: positions 128..159
// read the IRQ vector table of the program image (BOULA's B80 reaches 128 and plays pattern
// 255, which is empty: past the loaded module the window reads 0).
u8 pattern_at_order(const State& s, u16 order);

// The step of a note. Original: ProcessChannelCell's step table read, unchecked. The loader
// turns every cell's period into a note of 1..36, so only a cell it never converted (a damaged
// module, read past its patterns) can name a larger one; it reads past the table.
u16 step_of_note(const State& s, u16 note);

// The loop end the mixer stores when a looping sample wraps inside a block. Original:
// MixChannelWrap stores loop start + loop length at ChannelEnd + 16 * instrument, the instrument
// record offset applied to the channel array. It reaches the channel that wrapped only when that
// is channel 0 playing instrument 0; the wrapping channel's own end is set at the end of the
// block. Instrument 0 hits channel 0's end, 1 its effect, 2 its note, 3 its volume slide (GLACE
// wraps instrument 2, MYSTERY 3: channel 0's volume then goes to 40h at the next tick), and
// instrument 4 + i the length of instrument i (PRES wraps 5, PRESENTA 9 and 13: the next notes
// of instruments 1, 5 and 9 end where the wrapping instrument's loop ends).
void store_loop_end_at_instrument_index(State& s, u16 instrument, u16 loop_end);

// 1 + the highest pattern number in the first `song_length` orders (byte arithmetic): the number
// of patterns the loader converts. Original: the scan in ActivateResourceSlot, which counts
// song_length bytes from the order table, 65536 when it is 0. Past 128 it reads what follows the
// order table (the shipped songs have 2 to 22 orders).
u8 pattern_count_of(const State& s, u8 song_length);

// The effect bank offset and length of effect `id`. Original: StartSoundEffect indexes the
// 11-entry effect table with id * 4, unchecked and wrapping at 16 bits (id 0x4001 is effect 1).
// Past the table it reads the original's data segment, and the length is read after the
// position has been stored, so an id that indexes the effect voice itself reads the new
// position. The game only sends 0..10.
void start_effect(State& s, u16 id);

}  // namespace pre2::audio::core
