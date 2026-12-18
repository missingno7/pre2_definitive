// The original's data segment, reconstructed from the typed state.
//
// The original keeps the driver's state in its DATA segment, and a few of its reads index a
// table without a check (quirks.hpp): past the table they read whatever the segment holds there.
// This file is the one place that knows that layout. It serves two purposes:
//  - verification: the parity test compares the whole segment, as the engine reconstructs it,
//    with the reconstruction's own engine after every block (Engine::debug_view);
//  - the unchecked reads, which only a damaged module or an effect number past the table make,
//    read the byte the original would read.
// Only the audio driver's part of the segment is modelled (the reconstruction's compatibility
// arena: offsets 0B5Eh to 23C0h); every other byte reads as 0.
#pragma once

#include <span>

#include "audio/core/state.hpp"

namespace pre2::audio::core {

inline constexpr u32 kDataSegmentBytes = 0x10000;

// The offsets the unchecked reads start from. Original: DATA offsets of MODULE1.
namespace data_offset {
inline constexpr u16 kOrderTable = 0x0DC7;
inline constexpr u16 kStepTable = 0x0EBB;
inline constexpr u16 kVolumeTable = 0x12C1;
inline constexpr u16 kEffectStarts = 0x1009;    // 11 entries of 4 bytes: start, length
inline constexpr u16 kEffectLengths = 0x100B;
}  // namespace data_offset

// Writes every modelled byte of the segment into `out`; other bytes are left as they are (zero
// them once).
void write_data_segment(const State& s, std::span<u8, kDataSegmentBytes> out);

// One byte, or one little-endian word (its second byte at offset + 1, wrapping), of the segment.
u8 data_segment_byte(const State& s, u16 offset);
u16 data_segment_word(const State& s, u16 offset);

}  // namespace pre2::audio::core
