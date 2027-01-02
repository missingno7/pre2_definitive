// The state of the faithful tracker and mixer: what the original's sound driver keeps between
// block interrupts, as typed records. Nothing here is laid out like the original's memory; the
// few places where the original reads or writes outside the record it means are named functions
// (quirks.hpp).
#pragma once

#include <array>
#include <optional>

#include "audio/engine.hpp"
#include "core/int.hpp"

namespace pre2::audio::core {

inline constexpr unsigned kChannels = 4;            // music channels
inline constexpr unsigned kInstrumentSlots = 31;    // instrument records (a module uses 15 or 31)
inline constexpr unsigned kOrderTableBytes = 128;
inline constexpr unsigned kBlockBytes = kBlockSamples;   // 168 output bytes per block
inline constexpr unsigned kFullVolume = 64;
inline constexpr u16 kNotPlaying = 0xFFFF;          // a channel position: the channel is silent

// The module window: the original's loader copies the module into a fixed allocation and the
// tracker and mixer address it as paragraph:offset (16-bit offsets that wrap inside their
// segment). 50000h bytes cover every pattern a pattern number can name (255 * 64 paragraphs)
// plus a wrapped 64 KiB row offset; bytes past it read as 0.
inline constexpr u32 kModuleWindowBytes = 0x50000;
inline constexpr u32 kLoaderCopyBytes = 0x105B0;    // what the loader copies into the window
inline constexpr u32 kEffectBankBytes = 0x10000;    // the converted effect bank (one segment)

// One music channel. Original: the word arrays ChannelPos .. ChannelPhase.
struct Channel {
    u16 position = 0;       // byte offset into the sample of the next byte to play; kNotPlaying
    u16 end = 0;            // the sample (or loop) end: the last byte played is the one at `end`
    u16 instrument = 0;     // zero-based instrument record
    u16 effect = 0;         // the last cell's effect word, command << 8 | parameter (recorded only)
    u16 step = 0;           // pitch, from the step table: signed 8.8 extra advance per output byte
    u16 note = 0;           // the last cell's note index, 1..36 (recorded only)
    u16 volume = 0;         // 0..64
    u16 volume_slide = 0;   // signed amount added every tick (Axy), cleared by every cell
    u16 phase = 0;          // the fraction of the sample position, 0..FFh between blocks
};

// One instrument record. Original: InstrumentTable, 16-byte records (the last four bytes are
// never written). Lengths and loop points are in bytes, relative to the sample's first byte.
struct Instrument {
    u16 length = 0;
    u16 volume = 0;             // 0..64
    u16 loop_start = 0;
    u16 loop_length = 0;        // 2 or less: the sample plays once
    u16 sample_offset = 0;      // where the sample starts in its paragraph, 0..15
    u16 sample_paragraph = 0;   // the sample's paragraph in the module window
};

// The song being played. Original: SongSpeed .. OrderTable.
struct Song {
    u8 speed = 1;               // ticks per row (Fxx); 0 means 256
    u8 ticks_left = 1;          // the row is played when this counts down to 0
    u16 order = 0;              // position in the order table (not range checked)
    u16 row = 0;                // row in the pattern; the order advances when it reaches 64
    u8 length = 0;              // song length: the order wraps when its low byte exceeds it
    u8 pattern_count = 0;       // 1 + the highest pattern number in the played orders
    u8 instrument_count = 0;    // 15 or 31
    u16 pattern_data_offset = 0;   // where pattern 0 starts in the module window
    std::array<u8, kOrderTableBytes> orders{};
};

// The one sound-effect voice. Original: SfxPlayPos, SfxBytesLeft.
struct EffectVoice {
    u16 position = 0xFFFF;      // offset of the next byte in the effect bank
    u16 bytes_left = 0;         // 0: no effect playing
};

// The output blocks. Original: PCM buffers A and B, played and mixed in turn, and buffer C after
// them. The mixer writes one byte more than the block for every loop wrap or one-shot end inside
// the block (the wrap does not count as a byte), so a block mixed into A spills into the start of
// B (the block being played, already published) and one mixed into B spills into C (the
// original's fallback DMA buffer, never played here). The spill is at most 168 bytes (the
// mixer's bound on the wraps of a block), so three blocks hold every byte the mixer can write.
struct OutputBlocks {
    std::array<u8, 3 * kBlockBytes> bytes{};
    u16 play = 0;                // offset of the block being played (buffer A at start)
    u16 mix = kBlockBytes;       // offset of the block being mixed (buffer B at start)
};

// Everything the faithful core keeps.
struct State {
    Song song;
    std::array<Channel, kChannels> channels{};
    std::array<Instrument, kInstrumentSlots> instruments{};
    EffectVoice effect;
    OutputBlocks blocks;

    // Values the original's mixer leaves behind and never reads back: for the parity test.
    u16 last_mixed_channel = 0;               // Original: MixChannelOffset (channel * 2)
    std::optional<u16> last_wrap_volume;      // Original: MixSavedVolumeRow, as a volume

    // The command gates of the block chain.
    bool device = false;          // DeviceInit received: a Sound Blaster is there
    bool music = false;           // the music path is enabled (not /B)
    bool sound_on = false;        // F3 (SoundState bit 0)
    bool ready = false;           // the resource loader's readiness bit
    bool armed = false;           // a block boundary is pending

    std::array<u8, kModuleWindowBytes> module{};    // the module window, transformed in place
    std::array<u8, kEffectBankBytes> effect_bank{};  // the converted effect bank
};

}  // namespace pre2::audio::core
