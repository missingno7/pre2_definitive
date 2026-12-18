// The faithful mixer: one 168-byte block of 8-bit PCM from the effect voice and four music
// channels. Original: SbMixBlock and MixChannel (src/MODULE1.ASM; c/sound.c of the
// reconstruction). All sums are bytes that wrap; nothing clips.
#include "audio/core/core.hpp"

#include "audio/core/quirks.hpp"

namespace pre2::audio::core {

namespace {

// More wraps than this in one block mean a loop that starts past its own end (a damaged module):
// the position never passes the limit and the original never leaves the block.
constexpr unsigned kMaxWrapsPerBlock = kBlockBytes;
// The byte of a wrap or of the one-shot end does not count, so a channel writes up to 168 bytes
// plus one per wrap: 336 at most (at the wrap that exceeds the bound, at most 167 bytes have
// counted). From the second buffer that ends with the third.
static_assert(kBlockBytes + kBlockBytes + kMaxWrapsPerBlock <= std::tuple_size_v<decltype(OutputBlocks::bytes)>);

u8 module_byte(const State& s, u16 paragraph, u16 offset) {
    const u32 at = static_cast<u32>(paragraph) * 16 + offset;
    return at < s.module.size() ? s.module[at] : u8{0};
}

// Original: MixChannelOneShotFade. A one-shot sample ended inside the block: the last output byte
// P (everything mixed into it so far) is added to the following bytes as P, P - 1, ..., 1 while
// the block lasts. The channel's fields are not touched.
void fade_after_one_shot(State& s, unsigned& out, unsigned bytes_left) {
    u8 decay = s.blocks.bytes[out - 1];
    if (decay == 0) return;
    do {
        s.blocks.bytes[out] = static_cast<u8>(s.blocks.bytes[out] + decay);
        ++out;
        if (--decay == 0) return;
    } while (--bytes_left != 0);
}

// Original: MixChannel, MixChannelWrap, MixChannelStore.
void mix_channel(State& s, unsigned channel) {
    s.last_mixed_channel = static_cast<u16>(channel);
    Channel& c = s.channels[channel];
    if (c.position == kNotPlaying) return;

    const u16 volume = c.volume;
    const u16 step = c.step;
    const Instrument& instrument = s.instruments[c.instrument];
    const u16 paragraph = instrument.sample_paragraph;
    // Positions in the sample's paragraph, 16-bit. The limit is inclusive: the byte at the end
    // is played too, and it is the byte after the sample.
    u16 read = static_cast<u16>(instrument.sample_offset + c.position);
    const u16 limit = static_cast<u16>(instrument.sample_offset + c.end);
    u16 phase = c.phase;
    unsigned out = s.blocks.mix;
    unsigned bytes_left = kBlockBytes;
    unsigned wraps = 0;

    for (;;) {
        const u8 sample = module_byte(s, paragraph, read);
        ++read;
        s.blocks.bytes[out] = static_cast<u8>(s.blocks.bytes[out] + scaled_sample(s, volume, sample));
        ++out;
        // The pitch: the step's 8.8 sum, whose high byte is a signed extra advance.
        phase = static_cast<u16>(phase + step);
        read = static_cast<u16>(read + static_cast<i8>(phase >> 8));
        phase &= 0x00FFu;
        if (read > limit) {   // the sample (or its loop) ended inside the block
            s.last_wrap_volume = volume;
            if (instrument.loop_length <= 2) {
                fade_after_one_shot(s, out, bytes_left);
                break;
            }
            if (++wraps > kMaxWrapsPerBlock) {   // a damaged module: the channel goes silent
                c.position = kNotPlaying;
                return;
            }
            // The loop restarts at the loop start counted from the paragraph, not from the
            // sample (the sample offset is not added), and the limit stays the sample's end
            // for the rest of the block. This byte does not count.
            read = instrument.loop_start;
            store_loop_end_at_instrument_index(s, c.instrument, static_cast<u16>(instrument.loop_length + read));
            continue;
        }
        if (--bytes_left == 0) break;
    }

    // The next block resumes here; past the end the sample loops or stops. The end is read again:
    // the loop-end store above may have changed it (channel 0, instrument 0).
    c.phase = phase;
    const u16 position = static_cast<u16>(read - instrument.sample_offset);
    if (c.end > position) {
        c.position = position;
        return;
    }
    c.position = kNotPlaying;
    if (instrument.loop_length > 2) {
        c.position = instrument.loop_start;
        c.end = static_cast<u16>(instrument.loop_length + instrument.loop_start);
    }
}

// Original: SbMixBlock's effect part. Copies whole words of the effect (min(bytes left, 168)
// bytes, an odd count drops its last byte) and zeroes whole words after them: with an odd count
// the block's last two bytes keep what they held. Offsets wrap in the bank's segment.
void mix_effect(State& s) {
    u8* out = s.blocks.bytes.data() + s.blocks.mix;
    const u16 left = s.effect.bytes_left;
    if (left == 0) {
        for (unsigned k = 0; k < kBlockBytes; ++k) out[k] = 0;
        return;
    }
    const u16 n = left < kBlockBytes ? left : static_cast<u16>(kBlockBytes);
    s.effect.bytes_left = static_cast<u16>(left - n);
    const unsigned copied = n / 2u * 2u;
    const unsigned zeroed = (kBlockBytes - n) / 2u * 2u;
    for (unsigned k = 0; k < copied; ++k) out[k] = s.effect_bank[static_cast<u16>(s.effect.position + k)];
    for (unsigned k = 0; k < zeroed; ++k) out[copied + k] = 0;
    s.effect.position = static_cast<u16>(s.effect.position + copied);
}

}  // namespace

void mix_block(State& s) {
    mix_effect(s);
    if (!s.music) return;
    mix_channel(s, 0);
    mix_channel(s, 1);
    mix_channel(s, 2);
    // The effect voice takes the fourth channel's place: it is mixed only once the effect's
    // last bytes have been copied (its position does not advance meanwhile).
    if (s.effect.bytes_left != 0) return;
    mix_channel(s, 3);
}

}  // namespace pre2::audio::core
