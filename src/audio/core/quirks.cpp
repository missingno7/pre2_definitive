#include "audio/core/quirks.hpp"

#include "audio/core/data_segment.hpp"

namespace pre2::audio::core {

u8 scaled_sample(const State& s, u16 volume, u8 sample) {
    if (volume < kVolumeRows) return kVolumeTable[volume * 64u + sample];
    return data_segment_byte(s, static_cast<u16>((volume << 6) + data_offset::kVolumeTable + sample));
}

u8 pattern_at_order(const State& s, u16 order) {
    if (order < kOrderTableBytes) return s.song.orders[order];
    if (order < kOrderTableBytes + sizeof reference::kAfterOrderTable)
        return reference::kAfterOrderTable[order - kOrderTableBytes];
    return data_segment_byte(s, static_cast<u16>(data_offset::kOrderTable + order));
}

u16 step_of_note(const State& s, u16 note) {
    if (note < std::size(reference::kSteps)) return reference::kSteps[note];
    return data_segment_word(s, static_cast<u16>(data_offset::kStepTable + 2 * note));
}

void store_loop_end_at_instrument_index(State& s, u16 instrument, u16 loop_end) {
    Channel& first = s.channels[0];
    switch (instrument) {
        case 0: first.end = loop_end; break;
        case 1: first.effect = loop_end; break;
        case 2: first.note = loop_end; break;
        case 3: first.volume_slide = loop_end; break;
        default: s.instruments[instrument - 4u].length = loop_end; break;
    }
}

u8 pattern_count_of(const State& s, u8 song_length) {
    u8 highest = 0;
    if (song_length != 0 && song_length <= kOrderTableBytes) {
        for (unsigned i = 0; i < song_length; ++i)
            if (s.song.orders[i] > highest) highest = s.song.orders[i];
    } else {
        const u32 count = song_length != 0 ? song_length : 0x10000u;
        for (u32 i = 0; i < count; ++i) {
            const u8 b = data_segment_byte(s, static_cast<u16>(data_offset::kOrderTable + i));
            if (b > highest) highest = b;
        }
    }
    return static_cast<u8>(highest + 1);
}

void start_effect(State& s, u16 id) {
    const u16 index = static_cast<u16>(id << 2);
    if (index < 4 * kSfxCount) {
        const unsigned effect = index / 4;
        u16 start = 0;
        for (unsigned i = 0; i < effect; ++i) start = static_cast<u16>(start + kSfxLengths[i]);
        s.effect.position = start;
        s.effect.bytes_left = kSfxLengths[effect];
        return;
    }
    s.effect.position = data_segment_word(s, static_cast<u16>(data_offset::kEffectStarts + index));
    s.effect.bytes_left = data_segment_word(s, static_cast<u16>(data_offset::kEffectLengths + index));
}

}  // namespace pre2::audio::core
