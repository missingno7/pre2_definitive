// API-level tests of pre2-audio that need the game data but not the reconstruction.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "audio/engine.hpp"
extern "C" {
#include "sqz.h"
}

using namespace pre2;
using namespace pre2::audio;

namespace {
int g_failures = 0;
#define CHECK(cond, ...)                                              \
    do {                                                              \
        if (!(cond)) {                                                \
            ++g_failures;                                             \
            std::printf("FAIL line %d: %s: ", __LINE__, #cond);       \
            std::printf(__VA_ARGS__);                                 \
            std::printf("\n");                                        \
        }                                                             \
    } while (0)

std::vector<u8> decode_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { std::printf("cannot read %s\n", path.c_str()); std::exit(2); }
    const std::vector<u8> packed{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
    u8* out = nullptr;
    std::size_t n = 0;
    if (sqz_decode(packed.data(), packed.size(), &out, &n)) { std::printf("sqz failed %s\n", path.c_str()); std::exit(2); }
    std::vector<u8> v(out, out + n);
    std::free(out);
    return v;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: audio_engine_test <game data dir>\n"); return 2; }
    const std::string dir = argv[1];
    std::vector<u8> bank = decode_file(dir + "/SAMPLE.SQZ");
    std::array<std::vector<u8>, kSongSlots> songs;
    EngineAssets assets;
    assets.sample_bank = bank;
    int files = 0;
    for (int i = 0; i < kSongSlots; ++i) {
        if (!kSongFiles[static_cast<std::size_t>(i)]) continue;
        songs[static_cast<std::size_t>(i)] = decode_file(dir + "/" + kSongFiles[static_cast<std::size_t>(i)]);
        assets.songs[static_cast<std::size_t>(i)].decoded = songs[static_cast<std::size_t>(i)];
        ++files;
    }
    CHECK(files == 12, "twelve music files, got %d", files);
    u32 total = 0;
    for (u16 l : kSfxLengths) total += l;
    CHECK(total == 0xED60, "effect lengths sum %x", total);
    CHECK(bank.size() >= total, "bank size %zu", bank.size());

    // construction errors
    bool threw = false;
    try { Engine e(EngineAssets{}); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw, "empty bank accepted");

    Engine e(assets);
    CHECK(!e.block_chain_armed(), "armed at construction");
    CHECK(!e.mix_block().has_value(), "block without a chain");
    CHECK(!e.apply(Command::output_start()).block.has_value(), "start without device published");
    CHECK(!e.apply(Command::song_end(5)).accepted, "slot 5 has no music");

    e.apply(Command::device_init(true));
    e.apply(Command::song_begin(1));
    CHECK(e.apply(Command::song_end(1)).accepted, "song_end 1");
    const CommandResult st = e.apply(Command::output_start());
    CHECK(st.block.has_value(), "output_start publishes the stale buffer");
    CHECK(st.block && *st.block == PcmBlock{}, "the first block is silent");
    e.apply(Command::output_ready(true));
    CHECK(e.block_chain_armed(), "armed");

    // the music is audible within a second, and an effect changes the output
    bool audible = false;
    int consumed = 0;
    for (int i = 0; i < 100; ++i) {
        ++consumed;
        const auto b = e.mix_block();
        CHECK(b.has_value(), "chain stopped");
        if (!b) break;
        for (u8 v : *b) audible |= v != 0;
    }
    CHECK(audible, "song 1 silent for 100 blocks");

    // determinism: a second engine with the same commands produces the same stream
    Engine f(assets);
    f.apply(Command::device_init(true));
    f.apply(Command::song_begin(1));
    f.apply(Command::song_end(1));
    f.apply(Command::output_start());
    f.apply(Command::output_ready(true));
    for (int i = 0; i < consumed; ++i) f.mix_block();
    for (int i = 0; i < 500; ++i) {
        if (i % 40 == 0) { e.apply(Command::sound_effect(static_cast<u16>(i % 11))); f.apply(Command::sound_effect(static_cast<u16>(i % 11))); }
        CHECK(e.mix_block() == f.mix_block(), "engines diverged at block %d", i);
    }

    // moves keep working
    Engine g(std::move(f));
    CHECK(g.block_chain_armed(), "moved engine armed");
    std::printf("audio_engine_test: %s\n", g_failures ? "FAILED" : "ok");
    return g_failures ? 1 : 0;
}
