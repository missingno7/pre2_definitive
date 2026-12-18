// The layout of the audio driver's part of the original's DATA segment (src/MODULE1.ASM; the
// reconstruction's audit, build/audit/audio_native.md section 4). The offsets are the data being
// modelled.
#include "audio/core/data_segment.hpp"

#include <cstring>

#include "audio/core/quirks.hpp"

namespace pre2::audio::core {

namespace {

// Words at fixed offsets.
constexpr u16 kMixChannelOffset = 0x0B62;
constexpr u16 kEffectJumpTable = 0x0B64;       // 16 code offsets, one per effect command
constexpr u16 kSongSpeed = 0x0B84;             // byte
constexpr u16 kSongTickCount = 0x0B85;         // byte
constexpr u16 kSongOrderPos = 0x0B86;
constexpr u16 kSongRow = 0x0B88;
// Per-channel word arrays (channel * 2).
constexpr u16 kChannelPos = 0x0B8A;
constexpr u16 kChannelEnd = 0x0B92;
constexpr u16 kChannelInstrument = 0x0B9A;
constexpr u16 kChannelEffect = 0x0BA2;
constexpr u16 kChannelStep = 0x0BAA;
constexpr u16 kChannelNote = 0x0BB2;
constexpr u16 kChannelVolume = 0x0BBA;
constexpr u16 kChannelVolumeSlide = 0x0BC2;
constexpr u16 kChannelPhase = 0x0BCA;
constexpr u16 kInstrumentTable = 0x0BD2;       // 31 records of 16 bytes
constexpr u16 kSongLength = 0x0DC2;            // byte
constexpr u16 kPatternCount = 0x0DC3;          // byte
constexpr u16 kInstrumentCount = 0x0DC4;       // byte
constexpr u16 kPatternDataOffset = 0x0DC5;
constexpr u16 kIrqVectorTable = 0x0E47;        // 32 bytes after the order table
constexpr u16 kPeriodTable = 0x0E75;
constexpr u16 kSfxPlayPos = 0x1004;
constexpr u16 kSfxBytesLeft = 0x1006;
constexpr u16 kMixSavedVolumeRow = 0x10B9;
constexpr u16 kPlayBuffer = 0x10C1;            // offset of the block being played
constexpr u16 kMixBuffer = 0x10C5;             // offset of the block being mixed
constexpr u16 kPcmBuffers = 0x10C9;            // buffers A, B, C
constexpr u16 kModelledBegin = 0x0B5E;
constexpr std::size_t kModelledEnd = data_offset::kVolumeTable + kVolumeTable.size();

// The effect jump table holds code offsets; only which handler an entry names matters.
constexpr u16 kIgnoreEffect = 0x2390;
constexpr u16 kEffectHandlers[16] = {
    kIgnoreEffect, kIgnoreEffect, kIgnoreEffect, kIgnoreEffect, kIgnoreEffect, kIgnoreEffect,
    kIgnoreEffect, kIgnoreEffect, kIgnoreEffect, kIgnoreEffect,
    0x2391,   // A: EffectVolumeSlide
    0x23AA,   // B: EffectPositionJump
    0x23B6,   // C: EffectSetVolume
    0x23C4,   // D: EffectPatternBreak
    kIgnoreEffect,
    0x23CF,   // F: EffectSetSpeed
};

// Every modelled field, in segment order, handed to a sink. Offsets wrap at 16 bits in the sink.
template <class Sink>
void describe(const State& s, Sink& out) {
    out.word(kMixChannelOffset, static_cast<u16>(s.last_mixed_channel * 2));
    for (unsigned i = 0; i < 16; ++i) out.word(kEffectJumpTable + 2 * i, kEffectHandlers[i]);
    out.byte(kSongSpeed, s.song.speed);
    out.byte(kSongTickCount, s.song.ticks_left);
    out.word(kSongOrderPos, s.song.order);
    out.word(kSongRow, s.song.row);
    for (unsigned channel = 0; channel < kChannels; ++channel) {
        const Channel& c = s.channels[channel];
        const unsigned at = 2 * channel;
        out.word(kChannelPos + at, c.position);
        out.word(kChannelEnd + at, c.end);
        out.word(kChannelInstrument + at, c.instrument);
        out.word(kChannelEffect + at, c.effect);
        out.word(kChannelStep + at, c.step);
        out.word(kChannelNote + at, c.note);
        out.word(kChannelVolume + at, c.volume);
        out.word(kChannelVolumeSlide + at, c.volume_slide);
        out.word(kChannelPhase + at, c.phase);
    }
    for (unsigned i = 0; i < kInstrumentSlots; ++i) {
        const Instrument& r = s.instruments[i];
        const unsigned at = kInstrumentTable + 16 * i;
        out.word(at, r.length);
        out.word(at + 2, r.volume);
        out.word(at + 4, r.loop_start);
        out.word(at + 6, r.loop_length);
        out.word(at + 8, r.sample_offset);
        out.word(at + 10, r.sample_paragraph);
    }
    out.byte(kSongLength, s.song.length);
    out.byte(kPatternCount, s.song.pattern_count);
    out.byte(kInstrumentCount, s.song.instrument_count);
    out.word(kPatternDataOffset, s.song.pattern_data_offset);
    out.bytes(data_offset::kOrderTable, s.song.orders.data(), s.song.orders.size());
    out.bytes(kIrqVectorTable, reference::kAfterOrderTable, sizeof reference::kAfterOrderTable);
    for (unsigned i = 0; i < std::size(reference::kPeriods); ++i) out.word(kPeriodTable + 2 * i, reference::kPeriods[i]);
    for (unsigned i = 0; i < std::size(reference::kSteps); ++i) out.word(data_offset::kStepTable + 2 * i, reference::kSteps[i]);
    out.word(kSfxPlayPos, s.effect.position);
    out.word(kSfxBytesLeft, s.effect.bytes_left);
    u16 start = 0;
    for (unsigned i = 0; i < kSfxCount; ++i) {
        out.word(data_offset::kEffectStarts + 4 * i, start);
        out.word(data_offset::kEffectLengths + 4 * i, kSfxLengths[i]);
        start = static_cast<u16>(start + kSfxLengths[i]);
    }
    if (s.last_wrap_volume)
        out.word(kMixSavedVolumeRow, static_cast<u16>((*s.last_wrap_volume << 6) + data_offset::kVolumeTable));
    out.word(kPlayBuffer, static_cast<u16>(kPcmBuffers + s.blocks.play));
    out.word(kMixBuffer, static_cast<u16>(kPcmBuffers + s.blocks.mix));
    out.bytes(kPcmBuffers, s.blocks.bytes.data(), s.blocks.bytes.size());
    out.bytes(data_offset::kVolumeTable, kVolumeTable.data(), kVolumeTable.size());
}

// Every field lies inside the segment: no field wraps past its end.
struct ImageSink {
    std::span<u8, kDataSegmentBytes> image;
    void byte(unsigned at, u8 v) { image[at] = v; }
    void word(unsigned at, u16 v) {
        image[at] = static_cast<u8>(v);
        image[at + 1] = static_cast<u8>(v >> 8);
    }
    void bytes(unsigned at, const u8* p, std::size_t n) { std::memcpy(image.data() + at, p, n); }
};

struct ByteSink {
    unsigned wanted;
    u8 value = 0;
    void byte(unsigned at, u8 v) {
        if (at == wanted) value = v;
    }
    void word(unsigned at, u16 v) {
        if (at == wanted) value = static_cast<u8>(v);
        if (at + 1 == wanted) value = static_cast<u8>(v >> 8);
    }
    void bytes(unsigned at, const u8* p, std::size_t n) {
        if (wanted >= at && wanted - at < n) value = p[wanted - at];
    }
};

}  // namespace

void write_data_segment(const State& s, std::span<u8, kDataSegmentBytes> out) {
    ImageSink sink{out};
    describe(s, sink);
}

u8 data_segment_byte(const State& s, u16 offset) {
    if (offset < kModelledBegin || offset >= kModelledEnd) return 0;
    ByteSink sink{offset};
    describe(s, sink);
    return sink.value;
}

u16 data_segment_word(const State& s, u16 offset) {
    return static_cast<u16>(data_segment_byte(s, offset) | data_segment_byte(s, static_cast<u16>(offset + 1)) << 8);
}

}  // namespace pre2::audio::core
