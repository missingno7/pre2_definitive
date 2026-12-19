// A run is a function of the configuration and the input schedule, not of how advance() is
// chunked: the same key schedule driven with 1 ms, 16.6 ms and 5 s chunks (each split exactly at
// the key instants) must end in the same game state, scene counters and audio output.
//
// Usage: determinism_test [game-data-folder]   (default: $PRE2_GAME_DATA). Exit 0 = pass,
// 1 = mismatch, 2 = no data.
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
    put(r.bytes, s.clocks.timer_tick_count);
    put(r.bytes, s.clocks.last_frame_tick);
    put(r.bytes, s.rng.random_seed);
    put(r.bytes, s.game.current_level);
    put(r.bytes, s.game.lives);
    put(r.bytes, static_cast<u16>(s.game.score));
    put(r.bytes, static_cast<u16>(s.game.score >> 16));
    put(r.bytes, s.game.item_total);
    put(r.bytes, s.input_log.input_log_cursor);
    put(r.bytes, s.input_log.demo_playback);
    put(r.bytes, s.audio.sound_state);
    put(r.bytes, s.slots.player.x);
    put(r.bytes, s.slots.player.y);
    put(r.bytes, s.slots.player.frame);
    put(r.bytes, s.camera.camera_col);
    put(r.bytes, s.camera.camera_row);
    put(r.bytes, s.per_life.clock.sprite_pass_counter);
    put(r.bytes, static_cast<u8>(s.per_life.outcome.game_end));
    put(r.bytes, s.per_life.health.hearts);
    put(r.bytes, s.flow.program);
    put(r.bytes, s.flow.frame);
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

Summary run(const assets::AssetStore& store, LogicalDuration chunk, LogicalTime end) {
    Game game(store, GameConfig{});
    std::vector<AudioBlock> audio;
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
        for (AudioBlock& b : game.take_audio()) audio.push_back(b);
    }
    return summarize(game, audio);
}

bool same(const Summary& a, const Summary& b) {
    return a.bytes == b.bytes && a.sim_frame == b.sim_frame && a.sim_step == b.sim_step &&
           a.audio_blocks == b.audio_blocks && a.audio_hash == b.audio_hash && a.retraces == b.retraces;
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
        const Summary fine = run(store, ms(1), end);
        const Summary frame = run(store, LogicalDuration::from_ns(16'600'000), end);
        const Summary coarse = run(store, ms(5'000), end);
        std::printf("frames %u steps %u audio blocks %zu retraces %llu\n", fine.sim_frame, fine.sim_step, fine.audio_blocks,
                    static_cast<unsigned long long>(fine.retraces));
        if (!same(fine, frame) || !same(fine, coarse)) {
            std::printf("FAIL: the run depends on the advance() chunking\n");
            return 1;
        }
        std::printf("PASS\n");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "determinism_test: %s\n", e.what());
        return 1;
    }
}
