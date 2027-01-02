// The places where the original's sound driver reads or writes outside the record it means and the
// shipped music gets there. Each is one function: what the original does there and what it reaches.
// tests/audio/faithful_quirks_test.cpp checks each against the original's memory layout.
#pragma once

#include <array>

#include "audio/core/reference_data.hpp"
#include "audio/core/state.hpp"

namespace pre2::audio::core {

// Original: the volume table built at the Sound Blaster set-up, 65 rows (volume 0..64) of 64
// converted sample values: row v, column s holds v * s / 64. The 0C0h bytes after it in the
// program image follow it here, because the mixer reads them (scaled_sample).
inline constexpr unsigned kVolumeTableBytes = (kFullVolume + 1) * 64;
inline constexpr std::array<u8, kVolumeTableBytes + sizeof reference::kAfterVolumeTable> kVolumeTable = [] {
    std::array<u8, kVolumeTableBytes + sizeof reference::kAfterVolumeTable> t{};
    for (unsigned v = 0; v <= kFullVolume; ++v)
        for (unsigned s = 0; s < 64; ++s) t[v * 64 + s] = static_cast<u8>(v * s / 64);
    for (unsigned i = 0; i < sizeof reference::kAfterVolumeTable; ++i)
        t[kVolumeTableBytes + i] = reference::kAfterVolumeTable[i];
    return t;
}();

// A sample byte at a channel volume (0..64), as the mixer adds it to the output. Original:
// MixChannel's XLAT. Converted sample bytes are 0..63; the mixer also reads the byte after a
// sample's end (its limit is inclusive), which can be the next sample's first byte or the module's
// stale tail, unconverted. Then the index runs into the next row (volume v, byte s >= 64 reads row
// v + s / 64) or, at volume 64, into the bytes after the table. CODE, PRESENTA, MINES, KOOL and
// BOULA do this.
inline u8 scaled_sample(u16 volume, u8 sample) { return kVolumeTable[volume * 64u + sample]; }

// The pattern number at an order position. Original: TrackerTick's order read, unchecked. Past
// the 128-byte table it reads what follows it in the original's data. BOULA's B80 reaches 128 and
// plays pattern 255, which is empty. No song gets past the 32 bytes that are known here.
u8 pattern_at_order(const State& s, u16 order);

// The loop end the mixer stores when a looping sample wraps inside a block. Original:
// MixChannelWrap stores loop start + loop length at ChannelEnd + 16 * instrument, the instrument
// record offset applied to the channel array. It reaches the channel that wrapped only when that
// is channel 0 playing instrument 0; the wrapping channel's own end is set at the end of the
// block. Instrument 0 hits channel 0's end, 1 its effect, 2 its note, 3 its volume slide (GLACE
// wraps instrument 2, MYSTERY 3: channel 0's volume then goes to 40h at the next tick), and
// instrument 4 + i the length of instrument i (PRES wraps 5, PRESENTA 9 and 13: the next notes
// of instruments 1, 5 and 9 end where the wrapping instrument's loop ends).
void store_loop_end_at_instrument_index(State& s, u16 instrument, u16 loop_end);

}  // namespace pre2::audio::core
