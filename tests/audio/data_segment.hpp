// The original's data segment, laid out from the engine's typed state: for the comparison with the
// reconstruction's own engine after every block. Only the audio driver's part of the segment is
// there (the reconstruction's compatibility arena: offsets 0B5Eh to 23C0h); every other byte is 0.
#pragma once

#include <span>
#include <vector>

#include "audio/core/state.hpp"

namespace pre2::audio::core {

inline constexpr u32 kDataSegmentBytes = 0x10000;

// Original: DATA offsets of MODULE1.
namespace data_offset {
inline constexpr u16 kOrderTable = 0x0DC7;
inline constexpr u16 kStepTable = 0x0EBB;
inline constexpr u16 kVolumeTable = 0x12C1;
inline constexpr u16 kEffectStarts = 0x1009;    // 11 entries of 4 bytes: start, length
inline constexpr u16 kEffectLengths = 0x100B;
}  // namespace data_offset

// Writes every byte of the driver's part into `out`; other bytes are left as they are.
void write_data_segment(const State& s, std::span<u8, kDataSegmentBytes> out);

// The segment of an engine at this moment.
struct DataSegment {
    explicit DataSegment(const Engine& engine);
    u8 operator[](std::size_t at) const { return bytes[at]; }
    std::vector<u8> bytes;
};

}  // namespace pre2::audio::core
