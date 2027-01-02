// The faithful core's quirks (src/audio/core/quirks.hpp) against the original's memory layout.
//
// The original keeps the driver's state in its data segment, and two of its reads and one write
// index past the record they mean. The engine keeps typed state and names each of those places;
// data_segment.hpp lays the typed state out as the original does. Each check below does what the
// original does on that segment (the read or write at the original's offset) and compares it with
// the named function, over every index that a song can reach and random state.
// Then two of the mixer's layout effects through the engine: the spill of loop wraps past the
// block, which a restarted chain publishes, and the one-shot fade. Needs no game files.
#include <cstdio>
#include <memory>
#include <optional>
#include <vector>

#include "audio/core/core.hpp"
#include "audio/core/quirks.hpp"
#include "audio/engine.hpp"
#include "data_segment.hpp"

using namespace pre2;
using namespace pre2::audio;
using namespace pre2::audio::core;

namespace {

int g_failures = 0;
#define CHECK(cond, ...)                                                 \
    do {                                                                 \
        if (!(cond)) {                                                   \
            ++g_failures;                                                \
            std::printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond);  \
            std::printf(__VA_ARGS__);                                    \
            std::printf("\n");                                           \
            return;                                                      \
        }                                                                \
    } while (0)

u32 g_seed = 2024;
u32 rnd() { return g_seed = g_seed * 1664525u + 1013904223u, g_seed >> 8; }
u16 rnd16() { return static_cast<u16>(rnd()); }
u8 rnd8() { return static_cast<u8>(rnd()); }

// A state with every field random (the images too, sparsely).
std::unique_ptr<State> random_state() {
    auto s = std::make_unique<State>();
    s->song.speed = rnd8();
    s->song.ticks_left = rnd8();
    s->song.order = rnd16();
    s->song.row = rnd16();
    s->song.length = rnd8();
    s->song.pattern_count = rnd8();
    s->song.instrument_count = rnd8();
    s->song.pattern_data_offset = rnd16();
    for (u8& b : s->song.orders) b = rnd8();
    for (Channel& c : s->channels) c = {rnd16(), rnd16(), static_cast<u16>(rnd() % kInstrumentSlots), rnd16(), rnd16(), rnd16(), rnd16(), rnd16(), rnd16()};
    for (Instrument& r : s->instruments) r = {rnd16(), rnd16(), rnd16(), rnd16(), rnd16(), rnd16()};
    s->effect = {rnd16(), rnd16()};
    for (u8& b : s->blocks.bytes) b = rnd8();
    s->blocks.play = static_cast<u16>(rnd() % 2 ? 0 : kBlockBytes);
    s->blocks.mix = static_cast<u16>(kBlockBytes - s->blocks.play);
    s->last_mixed_channel = static_cast<u16>(rnd() % kChannels);
    if (rnd() % 2) s->last_wrap_volume = rnd16();
    return s;
}

std::vector<u8> image_of(const State& s) {
    std::vector<u8> image(kDataSegmentBytes, u8{0});
    write_data_segment(s, std::span<u8, kDataSegmentBytes>(image.data(), kDataSegmentBytes));
    return image;
}

// The original's XLAT: the byte at volume table + volume * 64 + sample, 16-bit.
void test_scaled_sample() {
    const auto s = random_state();
    const std::vector<u8> image = image_of(*s);
    for (u32 volume = 0; volume <= kFullVolume; ++volume) {
        for (u32 sample = 0; sample < 256; ++sample) {
            const u16 at = static_cast<u16>(data_offset::kVolumeTable + (volume << 6) + sample);
            CHECK(scaled_sample(static_cast<u16>(volume), static_cast<u8>(sample)) == image[at], "volume %u sample %u", volume, sample);
        }
    }
    // The table itself, and what the shipped songs reach past it.
    CHECK(scaled_sample(64, 63) == 63, "full volume");
    CHECK(scaled_sample(10, 64 + 5) == 11 * 5 / 64, "a byte of 64 or more reads the next row");
    CHECK(scaled_sample(64, 64) == reference::kAfterVolumeTable[0], "past the table at volume 64");
}

void test_pattern_at_order() {
    const auto s = random_state();
    const std::vector<u8> image = image_of(*s);
    for (u32 order = 0; order < kOrderTableBytes + sizeof reference::kAfterOrderTable; ++order)
        CHECK(pattern_at_order(*s, static_cast<u16>(order)) == image[static_cast<u16>(data_offset::kOrderTable + order)], "order %u", order);
    CHECK(pattern_at_order(*s, 128) == 0xFF, "BOULA's order 128 plays pattern 255");
}

// The original stores at ChannelEnd + 16 * instrument; the rest of the segment is unchanged.
void test_loop_end_store() {
    constexpr u16 kChannelEnd = 0x0B92;
    for (u16 instrument = 0; instrument < kInstrumentSlots; ++instrument) {
        const auto s = random_state();
        std::vector<u8> expected = image_of(*s);
        const u16 value = rnd16();
        const u16 at = static_cast<u16>(kChannelEnd + 16 * instrument);
        expected[at] = static_cast<u8>(value);
        expected[static_cast<u16>(at + 1)] = static_cast<u8>(value >> 8);
        store_loop_end_at_instrument_index(*s, instrument, value);
        CHECK(image_of(*s) == expected, "instrument %u", instrument);
    }
    // The named effects.
    auto s = random_state();
    store_loop_end_at_instrument_index(*s, 3, 0x1234);
    CHECK(s->channels[0].volume_slide == 0x1234, "instrument 3: channel 0's volume slide");
    store_loop_end_at_instrument_index(*s, 9, 0x4321);
    CHECK(s->instruments[5].length == 0x4321, "instrument 9: instrument 5's length");
}

// A module whose instrument 2 has 128 bytes and plays at one sample byte per output byte.
// Instrument 1 (4 bytes) puts instrument 2's first byte at the start of a paragraph, so that the
// raw loop start (the mixer does not add the sample's offset in its paragraph) is the loop start.
std::vector<u8> looping_module(unsigned loop_length_words) {
    std::vector<u8> m(0x43C + 1024 + 4 + 128, u8{0});
    m[0x14 + 22 + 1] = 2;          // instrument 1: 2 words
    m[0x14 + 30 + 22 + 1] = 64;    // instrument 2: 64 words
    m[0x14 + 30 + 25] = 64;        // volume
    m[0x14 + 30 + 29] = static_cast<u8>(loop_length_words);
    m[0x3B6] = 1;
    m[0x438] = 'M'; m[0x439] = '.'; m[0x43A] = 'K'; m[0x43B] = '.';
    m[0x43C] = 0x01; m[0x43D] = 0xAC; m[0x43E] = 0x20;   // row 0: C-2, instrument 2
    for (std::size_t i = 0; i < 128; ++i) m[0x43C + 1024 + 4 + i] = static_cast<u8>(0x40 + i % 16);
    return m;
}

// A block mixed into the first buffer spills one byte per wrap into the second, the block being
// played (already published). A chain restarted then (a song change, F3) publishes that buffer
// again, with the spill.
void test_spill_republished() {
    const std::vector<u8> bank(64, u8{0x80});
    const std::vector<u8> module = looping_module(8);
    EngineAssets a;
    a.sample_bank = bank;
    a.songs[4].decoded = module;
    Engine e(a);
    for (const Command& c : {Command::device_init(true), Command::song_begin(4), Command::song_end(4), Command::output_ready(true), Command::output_start()})
        e.apply(c);
    int checked = 0, differing = 0;
    for (int i = 0; i < 60; ++i) {
        const std::optional<PcmBlock> published = e.mix_block();
        CHECK(published.has_value(), "block %d", i);
        // The play buffer is the second one: the block just mixed went into the first.
        if (e.state().blocks.play != kBlockBytes) continue;
        const std::optional<PcmBlock> again = e.apply(Command::output_start()).block;
        CHECK(again.has_value(), "restart");
        // Only the spill differs: at most one byte per wrap, at the start of the buffer.
        for (unsigned k = 12; k < kBlockBytes; ++k) CHECK((*again)[k] == (*published)[k], "block %d byte %u", i, k);
        if (*again != *published) ++differing;
        ++checked;
    }
    CHECK(checked >= 20 && differing >= checked - 1, "%d restarts, %d with a spill", checked, differing);
}

// A one-shot sample that ends inside a block: the last output byte P (everything mixed into it)
// is added again to the following bytes as P, P - 1, ..., 1 (here over silence).
void test_one_shot_fade() {
    const std::vector<u8> bank(64, u8{0x80});
    const std::vector<u8> module = looping_module(0);
    EngineAssets a;
    a.sample_bank = bank;
    a.songs[17].decoded = module;   // the byte after this song's last sample is FFh
    Engine e(a);
    for (const Command& c : {Command::device_init(true), Command::song_begin(17), Command::song_end(17), Command::output_ready(true),
                             Command::output_start()})
        e.apply(c);
    e.mix_block();   // tick 1 plays row 0 and mixes the block
    const std::optional<PcmBlock> b = e.mix_block();   // that block, published
    CHECK(b.has_value(), "published");
    // The sample's 128 bytes and the byte after it, then the fade.
    const unsigned end = 129;
    const u8 last = scaled_sample(64, reference::kSongTails[17][0]);
    CHECK(last > kBlockBytes - end && (*b)[end - 1] == last, "the byte after the sample: %u", (*b)[end - 1]);
    for (unsigned k = 0; end + k < kBlockBytes; ++k)
        CHECK((*b)[end + k] == last - k, "fade byte %u: %u", k, (*b)[end + k]);
}

}  // namespace

int main() {
    test_scaled_sample();
    test_pattern_at_order();
    test_loop_end_store();
    test_spill_republished();
    test_one_shot_fade();
    if (g_failures) {
        std::printf("%d failures\n", g_failures);
        return 1;
    }
    std::printf("faithful quirks: ok\n");
    return 0;
}
