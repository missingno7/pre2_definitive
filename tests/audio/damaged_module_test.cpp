// Both engines on damaged modules, made here: they keep running and stay inside their memory.
//
//   (a) an instrument whose loop starts past its end: the original's mixer never leaves the
//       block; the engine ends the note;
//   (b) a module of 15 instruments that jumps to an order whose pattern lies in its sample data,
//       where the cells name instrument 19;
//   (c) a synthetic module with random bytes changed, many times over.
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

#include "audio/engine.hpp"
#include "audio/enhanced_engine.hpp"

using namespace pre2;
using namespace pre2::audio;

namespace {

constexpr std::size_t kSamples = 2048;

void put_be(std::vector<u8>& m, std::size_t at, unsigned words) {
    m[at] = static_cast<u8>(words >> 8);
    m[at + 1] = static_cast<u8>(words);
}

// 31 instruments, one pattern, instrument 1 of 2048 bytes; every row plays it at C-2.
std::vector<u8> make_module(unsigned loop_start_words, unsigned loop_length_words) {
    std::vector<u8> m(0x43C + 1024 + kSamples, u8{0});
    put_be(m, 0x14 + 22, kSamples / 2);
    m[0x14 + 25] = 64;
    put_be(m, 0x14 + 26, loop_start_words);
    put_be(m, 0x14 + 28, loop_length_words);
    m[0x3B6] = 1;
    m[0x438] = 'M';
    m[0x439] = '.';
    m[0x43A] = 'K';
    m[0x43B] = '.';
    for (std::size_t row = 0; row < 64; ++row) {
        const std::size_t cell = 0x43C + row * 16 + (row % 4) * 4;
        m[cell] = 0x01;   // period 428
        m[cell + 1] = 0xAC;
        m[cell + 2] = 0x10;   // instrument 1
    }
    for (std::size_t i = 0; i < kSamples; ++i) m[0x43C + 1024 + i] = static_cast<u8>(i * 5);
    return m;
}

// (b): no signature, so 15 instruments and the patterns at 258h. The first row jumps to order 100,
// pattern 1; the song has one pattern. The sample byte 40h becomes 30h in the loader's rescaling.
std::vector<u8> make_jump_into_samples() {
    std::vector<u8> m(0x258 + 1024 + kSamples, u8{0x40});
    std::fill(m.begin(), m.begin() + 0x258 + 1024, u8{0});
    put_be(m, 0x14 + 22, kSamples / 2);
    m[0x14 + 25] = 64;
    m[0x1D6] = 1;
    m[0x1D8 + 100] = 1;
    m[0x258 + 2] = 0x0B;
    m[0x258 + 3] = 100;
    return m;
}

unsigned g_sounding = 0;   // blocks with sound, so that the test is known to play something

void play(const std::vector<u8>& module, int blocks) {
    const std::vector<u8> bank(60768, u8{0});
    EngineAssets a;
    a.sample_bank = bank;
    a.songs[4].decoded = module;
    const Command start[] = {Command::device_init(true), Command::song_begin(4), Command::song_end(4), Command::output_ready(true),
                             Command::output_start()};
    Engine e(a);
    for (const Command& c : start) e.apply(c);
    for (int i = 0; i < blocks; ++i) {
        const std::optional<PcmBlock> b = e.mix_block();
        if (!b) break;
        for (const u8 s : *b) {
            if (s == (*b)[0]) continue;
            ++g_sounding;
            break;
        }
    }
    try {
        EnhancedEngine n(a, 48000);
        for (const Command& c : start) n.submit(LogicalTime{}, c, 0.0f);
        std::vector<float> out(2 * 960);
        for (int i = 0; i < blocks; ++i) n.render(out, LogicalDuration::from_ns(20'000'000));
    } catch (const std::invalid_argument&) {
        // a module its loader cannot describe; the asset layer does not let one through
    }
}

}  // namespace

int main() {
    play(make_module(0, 1), 200);
    const unsigned intact = g_sounding;
    play(make_module(0x2000, 8), 200);    // the loop starts past the sample's end
    play(make_module(0x7FF0, 0x7FFF), 200);
    play(make_jump_into_samples(), 200);
    u32 seed = 12345;
    auto next = [&] { return seed = seed * 1664525u + 1013904223u, seed >> 8; };
    for (int run = 0; run < 400; ++run) {
        std::vector<u8> m = make_module(next() % 1024, next() % 64);
        for (unsigned k = 1 + next() % 40; k > 0; --k) m[next() % (next() % 2 ? 0x43Cu : 0x83Cu)] = static_cast<u8>(next());
        if (next() % 4 == 0) m.resize(m.size() - next() % 2500);
        play(m, 60);
    }
    if (intact == 0) {
        std::printf("FAIL the intact module makes no sound\n");
        return 1;
    }
    std::printf("damaged modules: ok (%u blocks with sound)\n", g_sounding);
    return 0;
}
