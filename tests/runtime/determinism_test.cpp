// A run is a function of the configuration and the input schedule, not of how advance() is
// chunked: the same key schedule driven with 1 ms, 16.6 ms and 5 s chunks (each split exactly at
// the key instants) must agree at the game's committed observations and at the end.
//
// Usage: determinism_test [game-data-folder]   (default: $PRE2_GAME_DATA). Exit 0 = pass,
// 1 = mismatch, 2 = no data.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/keys.hpp"
#include "core/logical_time.hpp"
#include "runtime/game.hpp"
#include "../committed_trace.hpp"

namespace {

using namespace pre2;

struct KeyAt {
    LogicalTime at;
    Key key;
    bool down;
};

LogicalTime ms(std::int64_t v) { return LogicalDuration::from_ns(v * 1'000'000LL); }

// Into the front end, a live game through the menu, then play with walks, jumps, a pause and F3.
std::vector<KeyAt> schedule() {
    std::vector<KeyAt> k;
    auto press = [&](std::int64_t t, Key key, std::int64_t hold) {
        k.push_back({ms(t), key, true});
        k.push_back({ms(t + hold), key, false});
    };
    for (std::int64_t t = 2'000; t < 40'000; t += 1'500) press(t, Key::Space, 120);
    press(41'000, Key::Enter, 100);
    press(43'000, Key::Right, 3'000);
    press(46'500, Key::Space, 200);
    press(47'000, Key::Left, 800);
    press(48'500, Key::P, 100);
    press(49'500, Key::P, 100);
    press(50'500, Key::F3, 100);
    press(51'500, Key::F3, 100);
    press(52'000, Key::Right, 6'000);
    press(55'000, Key::Up, 400);
    return k;
}

struct Summary {
    std::vector<u8> bytes;      // selected state, in a fixed order
    u32 sim_frame = 0;
    u32 sim_step = 0;
    std::size_t audio_blocks = 0;
    u64 audio_hash = 1469598103934665603ULL;
    u64 retraces = 0;
};

template <class T>
void put(std::vector<u8>& out, const T& v) {
    const auto* p = reinterpret_cast<const u8*>(&v);
    out.insert(out.end(), p, p + sizeof v);
}

Summary summarize(Game& game, const std::vector<AudioBlock>& audio) {
    const GameState& s = game.state();
    Summary r;
    test::simulation_fields(s, [&](const auto&... values) { (put(r.bytes, values), ...); });
    r.sim_frame = game.scene().sim_frame;
    r.sim_step = game.scene().sim_step;
    r.audio_blocks = audio.size();
    for (const AudioBlock& b : audio) {
        put(r.bytes, b.start.sec);
        put(r.bytes, b.start.frac);
        for (u8 x : b.pcm) r.audio_hash = (r.audio_hash ^ x) * 1099511628211ULL;
    }
    r.retraces = game.scheduler().retrace_count;
    return r;
}

Summary run(const assets::AssetStore& store, LogicalDuration chunk, LogicalTime end, test::CommittedTrace& trace) {
    Game::Options options;
    options.observer = [&](const FlowEvent& e, const Game& g) { trace.observe(e, g); };
    Game game(store, GameConfig{}, options);
    const std::vector<KeyAt> keys = schedule();
    std::size_t next = 0;
    while (game.now() < end) {
        LogicalTime stop = game.now() + chunk;
        if (end < stop) stop = end;
        if (next < keys.size() && keys[next].at < stop) stop = keys[next].at;
        game.advance(stop - game.now());
        while (next < keys.size() && keys[next].at == game.now()) {
            game.key_event(keys[next].key, keys[next].down);
            ++next;
        }
        trace.take_audio(game);
    }
    return summarize(game, trace.pcm);
}

bool same(const Summary& a, const Summary& b) {
    return a.bytes == b.bytes && a.sim_frame == b.sim_frame && a.sim_step == b.sim_step &&
           a.audio_blocks == b.audio_blocks && a.audio_hash == b.audio_hash && a.retraces == b.retraces;
}

bool detects_audio_difference(test::CommittedTrace& trace, std::stringstream& recorded) {
    constexpr u32 step = 32;
    const auto point = std::find_if(trace.points.begin(), trace.points.end(), [](const auto& p) { return p.step == step; });
    if (point == trace.points.begin() || point == trace.points.end()) return false;
    const auto block = std::find_if(trace.pcm.begin(), trace.pcm.end(), [&](const AudioBlock& b) {
        return b.start > (point - 1)->at && b.start <= point->at;
    });
    if (block == trace.pcm.end()) return false;
    block->pcm.front() ^= 1;
    const auto mismatch = trace.difference(recorded);
    block->pcm.front() ^= 1;
    const std::string expected = "step " + std::to_string(step) + ": audio";
    std::printf("perturbed PCM: %s\n", mismatch.value_or("no difference").c_str());
    return mismatch == expected;
}

}  // namespace

int main(int argc, char** argv) {
    const char* folder = argc > 1 ? argv[1] : std::getenv("PRE2_GAME_DATA");
    if (!folder || !*folder) {
        std::fprintf(stderr, "determinism_test: no game data (argument or PRE2_GAME_DATA)\n");
        return 2;
    }
    try {
        const assets::FolderSource source{std::filesystem::path(folder)};
        const assets::AssetStore store(source);
        const LogicalTime end = ms(60'000);
        test::CommittedTrace fine_trace, frame_trace, coarse_trace;
        const Summary fine = run(store, ms(1), end, fine_trace);
        const Summary frame = run(store, LogicalDuration::from_ns(16'600'000), end, frame_trace);
        const Summary coarse = run(store, ms(5'000), end, coarse_trace);
        std::stringstream recorded;
        fine_trace.write(recorded);
        bool traces_equal = true;
        const auto compare = [&](const test::CommittedTrace& trace, const char* chunk) {
            if (const auto mismatch = trace.difference(recorded)) {
                std::printf("FAIL %s chunks versus 1 ms: %s\n", chunk, mismatch->c_str());
                traces_equal = false;
            }
        };
        compare(frame_trace, "16.6 ms");
        compare(coarse_trace, "5 s");
        const bool detector_ok = detects_audio_difference(fine_trace, recorded);
        if (!detector_ok) std::printf("FAIL: expected the PCM perturbation at step 32 in audio\n");
        std::printf("frames %u steps %u audio blocks %zu retraces %llu\n", fine.sim_frame, fine.sim_step, fine.audio_blocks,
                    static_cast<unsigned long long>(fine.retraces));
        if (!same(fine, frame) || !same(fine, coarse)) {
            std::printf("FAIL: the run depends on the advance() chunking\n");
            return 1;
        }
        if (!traces_equal || !detector_ok) return 1;
        std::printf("PASS\n");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "determinism_test: %s\n", e.what());
        return 1;
    }
}
