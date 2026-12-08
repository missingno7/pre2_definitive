// Shared helpers of the enhanced-audio tests: check macro, game-file loading, a synthetic module
// and effect bank (so most tests need no game data), and the command sequences of the game.
#pragma once

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <numbers>
#include <string>
#include <vector>

#include "audio/engine.hpp"
#include "core/logical_time.hpp"

namespace audio_test {

using namespace pre2;
using namespace pre2::audio;

inline int g_failures = 0;
#define CHECK(cond, ...)                                              \
    do {                                                              \
        if (!(cond)) {                                                \
            ++::audio_test::g_failures;                               \
            std::printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond); \
            std::printf(__VA_ARGS__);                                 \
            std::printf("\n");                                        \
        }                                                             \
    } while (0)

// ---- time ---------------------------------------------------------------------------------------

inline LogicalDuration microseconds(i64 us) { return LogicalDuration::from_ns(us * 1000); }
inline LogicalDuration frames_to_time(std::size_t frames, u32 rate) {
    // exact for the rates used by the tests (48000, 24000, 32000: units per frame is an integer)
    return LogicalDuration::from_units(static_cast<i64>(frames) * (kUnitsPerSecond / static_cast<i64>(rate)));
}

// ---- synthetic assets -----------------------------------------------------------------------------------

inline void put16(std::vector<u8>& v, std::size_t at, u16 w) {
    v[at] = static_cast<u8>(w >> 8);   // module words are big-endian
    v[at + 1] = static_cast<u8>(w);
}

// A cell of the module: period (0 = none), instrument 1..31 (0 = none), effect command, parameter.
struct Cell {
    u16 period = 0;
    u8 instrument = 0;
    u8 effect = 0;
    u8 param = 0;
};

// A 31-instrument module. Instrument 1: a 64-byte looping square-ish wave of amplitude `amp`
// (signed bytes) with a DC offset `dc`, instrument 2: a one-shot decaying ramp of 256 bytes.
// `rows` is a list of {order, row, channel, cell}; everything else is empty. The order table is
// `orders` (song length = its size).
struct SynthCell {
    int pattern, row, channel;
    Cell cell;
};

inline std::vector<u8> synth_module(const std::vector<u8>& orders, const std::vector<SynthCell>& cells, int amp = 40, int dc = 0) {
    const std::size_t patterns = [&] {
        u8 hi = 0;
        for (u8 o : orders) hi = std::max(hi, o);
        return static_cast<std::size_t>(hi) + 1;
    }();
    const std::size_t samples = 64 + 256;
    std::vector<u8> m(0x43C + patterns * 1024 + samples, 0);
    // instrument headers
    auto inst = [&](int i, u16 words, u8 vol, u16 loop_start_words, u16 loop_words) {
        const std::size_t at = 0x14 + static_cast<std::size_t>(i) * 30 + 0x16;
        put16(m, at, words);
        m[at + 2] = 0;
        m[at + 3] = vol;
        put16(m, at + 4, loop_start_words);
        put16(m, at + 6, loop_words);
    };
    for (int i = 0; i < 31; ++i) inst(i, 1, 0, 0, 1);
    inst(0, 32, 64, 0, 32);    // 64 bytes, looping all of it
    inst(1, 128, 48, 0, 1);    // 256 bytes, one-shot
    m[0x14 + 31 * 30] = static_cast<u8>(orders.size());
    m[0x14 + 31 * 30 + 1] = 0;
    for (std::size_t i = 0; i < orders.size(); ++i) m[0x14 + 31 * 30 + 2 + i] = orders[i];
    m[0x438] = 'M';
    m[0x439] = '.';
    m[0x43A] = 'K';
    m[0x43B] = '.';
    for (const SynthCell& c : cells) {
        const std::size_t at = 0x43C + static_cast<std::size_t>(c.pattern) * 1024 + static_cast<std::size_t>(c.row) * 16 + static_cast<std::size_t>(c.channel) * 4;
        m[at] = static_cast<u8>(((c.cell.instrument & 0xF0) | (c.cell.period >> 8)));
        m[at + 1] = static_cast<u8>(c.cell.period);
        m[at + 2] = static_cast<u8>(((c.cell.instrument & 0x0F) << 4) | (c.cell.effect & 0x0F));
        m[at + 3] = c.cell.param;
    }
    const std::size_t s0 = 0x43C + patterns * 1024;
    for (int i = 0; i < 64; ++i) m[s0 + static_cast<std::size_t>(i)] = static_cast<u8>(static_cast<i8>(dc + ((i < 32) ? amp : -amp)));
    for (int i = 0; i < 256; ++i) m[s0 + 64 + static_cast<std::size_t>(i)] = static_cast<u8>(static_cast<i8>(dc + amp * (255 - i) / 255));
    return m;
}

// An effect bank where effect k is a square wave of 16 bytes per period (525 Hz) and amplitude
// (k + 1) * 8 as signed 8-bit (so the output is easy to predict, and has no DC for the engine's
// DC blocker to remove).
inline std::vector<u8> synth_bank(int value_per_effect = 8) {
    std::size_t total = 0;
    for (u16 l : kSfxLengths) total += l;
    std::vector<u8> b(total + 64, 0);
    std::size_t at = 0;
    for (std::size_t k = 0; k < kSfxCount; ++k) {
        for (std::size_t i = 0; i < kSfxLengths[k]; ++i) b[at + i] = static_cast<u8>(static_cast<i8>((i % 16 < 8 ? 1 : -1) * static_cast<int>(k + 1) * value_per_effect));
        at += kSfxLengths[k];
    }
    return b;
}

// The commands of ActivateResourceSlot + the sound update that follows (the game's order).
inline std::vector<Command> start_song(u16 slot) {
    return {Command::song_begin(slot), Command::song_end(slot), Command::output_start(), Command::output_ready(true)};
}

// ---- game files --------------------------------------------------------------------------------------------

std::vector<u8> decode_file(const std::string& path);   // SQZ-decode (test-private decoder), exits on error

struct GameAudio {
    std::vector<u8> bank;
    std::array<std::vector<u8>, kSongSlots> songs;
    EngineAssets assets;
};
void load_game_audio(const std::string& dir, GameAudio& g);

}  // namespace audio_test
