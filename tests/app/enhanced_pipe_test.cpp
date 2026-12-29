// The enhanced audio path of the app: EnhancedPipe queue control on synthetic assets (no game
// files), and with the game files (optional first argument) the session with both paths running,
// switched during play.
//
// The queue control is the one of AudioPipe: start pads silence to the target, an underrun pads
// again, the drift trim is bounded and pulls the queue to the target against a device clock that
// runs fast or slow, a queue beyond one second is dropped, and a paused game (logical time
// standing still) produces nothing and no burst when it resumes.
//
// Usage: pre2-app-enhanced-pipe-test [game data dir]. Exit 0 = pass.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "app/enhanced_pipe.hpp"
#include "app/game_session.hpp"
#include "test_util.hpp"

namespace {

using namespace pre2;
using namespace pre2::app;
using audio_test::g_failures;

constexpr u32 kRate = 48000;

struct Assets {
    std::vector<u8> bank = audio_test::synth_bank();
    std::vector<u8> module;
    audio::EngineAssets assets;
    Assets() {
        // Order 0: a looping note on channel 0 at every row.
        std::vector<audio_test::SynthCell> cells;
        for (int row = 0; row < 64; row += 8) cells.push_back({0, row, 0, {428, 1, 0, 0}});
        module = audio_test::synth_module({0}, cells, 40);
        assets.sample_bank = bank;
        assets.songs[0].decoded = module;
    }
};

// A device that plays `rate * (1 + drift)` frames per second of logical time.
struct Device {
    double queued = 0;
    double drift = 0;
    double played_frames = 0;
    std::size_t underrun_pumps = 0;
};

AudioEvent event(LogicalTime at, audio::CommandKind kind, u16 id, float pan = 0.0f, bool positioned = false) {
    AudioEvent e;
    e.at = at;
    e.command.kind = static_cast<AudioCommandKind>(static_cast<u16>(kind));
    e.command.id = id;
    e.pan = pan;
    e.positioned = positioned;
    return e;
}

void start_music(EnhancedPipe& p) {
    p.add_event(event({}, audio::CommandKind::DeviceInit, 1));
    p.add_event(event({}, audio::CommandKind::SongBegin, 0));
    p.add_event(event({}, audio::CommandKind::SongEnd, 0));
    p.add_event(event({}, audio::CommandKind::OutputStart, 0));
    p.add_event(event({}, audio::CommandKind::OutputReady, 1));
}

// Pumps `steps` times with `step_ms` of logical time each; returns the pipe's output frames.
struct Run {
    LogicalTime now{};
    Device dev;
    std::vector<float> all;       // everything handed out
    std::size_t out_frames = 0;
    std::size_t clears = 0;
    void step(EnhancedPipe& p, double step_ms) {
        const LogicalDuration dt = LogicalDuration::from_ns(static_cast<i64>(step_ms * 1e6));
        now = now + dt;
        const double consumed = step_ms * 1e-3 * kRate * (1.0 + dev.drift);
        if (out_frames > 0 && dev.queued < consumed) ++dev.underrun_pumps;   // after the start
        dev.queued = std::max(0.0, dev.queued - consumed);
        std::vector<float> out;
        bool clear = false;
        p.pump(now, static_cast<std::size_t>(dev.queued), out, clear);
        if (clear) {
            dev.queued = 0;
            ++clears;
        }
        dev.queued += static_cast<double>(out.size() / 2);
        out_frames += out.size() / 2;
        all.insert(all.end(), out.begin(), out.end());
    }
};

EnhancedPipeConfig config() {
    EnhancedPipeConfig c;
    c.device_rate = kRate;
    c.channels = 2;
    return c;
}

void queue_control() {
    Assets a;
    {   // start: silence to the target, then the music
        EnhancedPipe p(a.assets, config());
        start_music(p);
        Run r;
        r.step(p, 20.0);
        const std::size_t target = p.target_frames();
        CHECK(target == 2880, "target frames %zu", target);
        CHECK(r.out_frames == target + 960, "first pump %zu frames (target %zu + 960)", r.out_frames, target);
        bool lead_silent = true;
        for (std::size_t i = 0; i < 2 * target; ++i) lead_silent = lead_silent && r.all[i] == 0.0f;
        CHECK(lead_silent, "the start pad is silent");
        CHECK(p.stats().silence_inserted == target, "pad counted");
        CHECK(p.stats().blocks == 5, "events counted");
    }
    {   // steady state against a device at the nominal rate, with the 16.67 ms frame cadence
        EnhancedPipe p(a.assets, config());
        start_music(p);
        Run r;
        for (int i = 0; i < 3600; ++i) r.step(p, 1000.0 / 60.0);   // 60 s
        CHECK(r.dev.underrun_pumps == 0, "no underrun at the nominal rate (%zu)", r.dev.underrun_pumps);
        CHECK(r.clears == 0, "no clear");
        CHECK(std::abs(p.stats().trim) <= EnhancedPipe::kMaxTrimPpm, "trim bounded");
        CHECK(p.stats().queue_min >= p.target_frames() / 2, "queue min %zu", p.stats().queue_min);
        CHECK(p.stats().queue_max <= 2 * p.target_frames(), "queue max %zu", p.stats().queue_max);
        // Frames follow logical time: 60 s at 48 kHz plus the start pad, scaled by the trim (at most
        // 1000 ppm).
        const double expect = 60.0 * kRate + static_cast<double>(p.target_frames());
        CHECK(std::abs(static_cast<double>(r.out_frames) - expect) < expect * 1.0e-3 + 100.0, "frames out %zu vs %.0f", r.out_frames, expect);
        float peak = 0;
        bool finite = true;
        for (float x : r.all) {
            finite = finite && std::isfinite(x);
            peak = std::max(peak, std::fabs(x));
        }
        CHECK(finite && peak > 0.01f && peak <= 1.0f, "output sane (peak %f)", static_cast<double>(peak));
    }
    for (const double drift : {-300e-6, 300e-6}) {   // a device clock off by 300 ppm
        EnhancedPipe p(a.assets, config());
        start_music(p);
        Run r;
        r.dev.drift = drift;
        for (int i = 0; i < 60 * 60 * 3; ++i) r.step(p, 1000.0 / 60.0);   // 3 minutes
        CHECK(r.dev.underrun_pumps == 0, "drift %.0f ppm: no underrun (%zu)", drift * 1e6, r.dev.underrun_pumps);
        CHECK(r.clears == 0, "drift: no clear");
        CHECK(p.stats().trim_min >= -EnhancedPipe::kMaxTrimPpm && p.stats().trim_max <= EnhancedPipe::kMaxTrimPpm, "drift: trim bounded");
        const double err_ms = (r.dev.queued - static_cast<double>(p.target_frames())) * 1000.0 / kRate;
        CHECK(std::abs(err_ms) < 25.0, "drift %.0f ppm: queue %.1f ms off the target after 3 min", drift * 1e6, err_ms);
        // the trim works against the drift: a slow device (less consumed) needs fewer frames produced
        if (drift < 0) CHECK(p.stats().trim > 0, "slow device: positive trim (%d)", p.stats().trim);
        else CHECK(p.stats().trim < 0, "fast device: negative trim (%d)", p.stats().trim);
    }
    {   // an underrun pads up to the target, once
        EnhancedPipe p(a.assets, config());
        start_music(p);
        Run r;
        for (int i = 0; i < 30; ++i) r.step(p, 20.0);
        const u64 inserted = p.stats().silence_inserted;
        const u64 under = p.stats().underruns;
        std::vector<float> out;
        bool clear = false;
        r.now = r.now + LogicalDuration::from_ns(20'000'000);
        p.pump(r.now, 0, out, clear);   // the device ran dry
        CHECK(!clear, "no clear");
        CHECK(p.stats().underruns == under + 1, "underrun counted");
        CHECK(p.stats().silence_inserted == inserted + p.target_frames() - 960, "padded up to the target (%llu)",
              static_cast<unsigned long long>(p.stats().silence_inserted - inserted));
        CHECK(out.size() / 2 == p.target_frames(), "queue after the push is the target (%zu)", out.size() / 2);
    }
    {   // a queue beyond one second is dropped
        EnhancedPipe p(a.assets, config());
        start_music(p);
        Run r;
        for (int i = 0; i < 10; ++i) r.step(p, 20.0);
        std::vector<float> out;
        bool clear = false;
        r.now = r.now + LogicalDuration::from_ns(20'000'000);
        p.pump(r.now, kRate + 100, out, clear);
        CHECK(clear && p.stats().clears == 1, "queue beyond one second cleared");
        CHECK(!out.empty(), "and refilled");
    }
    {   // a pause: logical time stands still, nothing is produced, and no burst follows
        EnhancedPipe p(a.assets, config());
        start_music(p);
        Run r;
        for (int i = 0; i < 20; ++i) r.step(p, 20.0);
        const std::size_t before = r.out_frames;
        for (int i = 0; i < 50; ++i) {
            std::vector<float> out;
            bool clear = false;
            p.pump(r.now, 2000, out, clear);
            CHECK(out.empty() && !clear, "paused: nothing produced");
        }
        CHECK(r.out_frames == before, "paused: frames unchanged");
        std::vector<float> out;
        bool clear = false;
        r.now = r.now + LogicalDuration::from_ns(10'000'000);
        p.pump(r.now, 2000, out, clear);
        CHECK(out.size() / 2 >= 478 && out.size() / 2 <= 482, "resumed: 10 ms is %zu frames, no burst", out.size() / 2);
    }
    {   // a long stall (the game advanced 5 s in one call) is rendered in chunks, with the same total
        EnhancedPipe p(a.assets, config());
        start_music(p);
        Run r;
        r.step(p, 20.0);
        r.step(p, 5000.0);
        const double expect = 5.02 * kRate + static_cast<double>(p.target_frames());
        CHECK(std::abs(static_cast<double>(r.out_frames) - expect) < expect * 1.0e-3 + 100.0, "stall: %zu frames vs %.0f", r.out_frames, expect);
        CHECK(r.dev.underrun_pumps == 1 && p.stats().underruns == 1, "stall: the device ran dry once");
    }
}

// Pan and gains reach the engine: an effect on the left is louder in the left channel.
void effects_and_channels() {
    Assets a;
    auto side_energy = [&](float pan, bool spatial) {
        EnhancedPipeConfig c = config();
        c.spatial = spatial;
        EnhancedPipe p(a.assets, c);
        p.add_event(event({}, audio::CommandKind::DeviceInit, 0));   // device without music
        p.add_event(event({}, audio::CommandKind::OutputReady, 1));
        p.add_event(event({}, audio::CommandKind::OutputStart, 0));
        p.add_event(event(LogicalTime{} + LogicalDuration::from_ns(10'000'000), audio::CommandKind::SoundEffect, 3, pan, true));
        Run r;
        for (int i = 0; i < 20; ++i) r.step(p, 20.0);
        double l = 0, rr = 0;
        for (std::size_t i = 0; i + 1 < r.all.size(); i += 2) {
            l += static_cast<double>(r.all[i]) * static_cast<double>(r.all[i]);
            rr += static_cast<double>(r.all[i + 1]) * static_cast<double>(r.all[i + 1]);
        }
        return std::pair<double, double>{l, rr};
    };
    const auto left = side_energy(-1.0f, true), right = side_energy(1.0f, true), flat = side_energy(-1.0f, false);
    CHECK(left.first > 0 && left.second < left.first * 1e-3, "a pan of -1 is left only");
    CHECK(right.second > 0 && right.first < right.second * 1e-3, "a pan of +1 is right only");
    CHECK(flat.first > 0 && std::abs(flat.first - flat.second) < flat.first * 1e-3, "spatial off: centred");

    // channel mapping: mono gets the downmix, more than two channels get silence beyond the pair
    for (const int channels : {1, 2, 6}) {
        EnhancedPipeConfig c = config();
        c.channels = channels;
        EnhancedPipe p(a.assets, c);
        start_music(p);
        std::vector<float> out;
        bool clear = false;
        p.pump(LogicalTime{} + LogicalDuration::from_ns(200'000'000), 0, out, clear);
        CHECK(out.size() % static_cast<std::size_t>(channels) == 0, "%d channels: whole frames", channels);
        bool extra_silent = true, any = false;
        for (std::size_t i = 0; i < out.size(); ++i) {
            const auto ch = i % static_cast<std::size_t>(channels);
            if (ch >= 2 && out[i] != 0.0f) extra_silent = false;
            if (out[i] != 0.0f) any = true;
        }
        CHECK(extra_silent && any, "%d channels: signal in the first ones only", channels);
    }
}

// The discarded original mix must resume sample-for-sample, including
// after drift, queue corrections, a stall or a change during a fade.
void original_on_standby() {
    for (u32 rate : {44100u, 48000u}) {
        AudioPipeConfig cfg;
        cfg.device_rate = rate;
        AudioPipe reference(cfg), standby(cfg);
        std::vector<float> a, b;
        std::vector<u8> block(168);
        LogicalTime now{};
        for (int i = 0; i < 400; ++i) {
            for (std::size_t j = 0; j < block.size(); ++j)
                block[j] = i % 23 < 5 ? 0 : static_cast<u8>(i + j);
            reference.add_block(now, block);
            standby.add_block(now, block);
            now = now + kAudioBlock;
            const auto queued = i % 37 == 0 ? 0u : i % 41 == 0 ? rate + 1 : i % 17 == 0 ? rate / 8 : rate / 25;
            const bool audible = i % 57 < 8;
            bool clear_a = false, clear_b = false;
            reference.pump(now, queued, a, clear_a);
            standby.pump(now, queued, b, clear_b, audible);
            CHECK(clear_a == clear_b && (audible ? a == b : b.empty()), "standby audio at block %d", i);
            CHECK(reference.stats().frames_out == standby.stats().frames_out && reference.stats().trim == standby.stats().trim,
                  "standby clock at block %d", i);
        }
    }
}

// The session with both paths (game files).
void session(const char* dir) {
    GameConfig gc;
    SessionOptions so;
    so.audio_rate = kRate;
    so.audio_channels = 2;
    GameSession s(dir, gc, so);
    CHECK(s.enhanced_audio() != nullptr, "the enhanced path exists (%s)", s.enhanced_audio_error().c_str());
    AudioSettings as;
    Run r;
    std::vector<float> out;
    bool clear = false;
    float peak = 0;
    bool finite = true;
    std::vector<bool> enhanced_seen;
    double queued = 0;
    for (int i = 0; i < 60 * 12; ++i) {
        if (i % 120 == 0) {   // every two seconds: the other path
            as.enhanced = (i / 120) % 2 == 0;
            as.music_gain = (i / 240) % 2 == 0 ? 1.0f : 0.5f;
            s.set_audio(as);
        }
        s.advance(LogicalDuration::from_ns(16'666'667));
        queued = std::max(0.0, queued - 16.666667e-3 * kRate);
        s.pump_audio(static_cast<std::size_t>(queued), out, clear);
        if (clear) queued = 0;
        queued += static_cast<double>(out.size() / 2);
        for (float x : out) {
            finite = finite && std::isfinite(x);
            // the original's own mix can exceed 1.0 (resampler overshoot); the enhanced one never does
            if (as.enhanced && i % 120 >= 4) peak = std::max(peak, std::fabs(x));
        }
        if (i % 120 == 119) enhanced_seen.push_back(s.audio_status() && s.audio_status()->enhanced);
    }
    CHECK(finite && peak <= 1.0f && peak > 0.01f, "session output sane (peak %f)", static_cast<double>(peak));
    CHECK(enhanced_seen.size() == 6, "six windows");
    for (std::size_t w = 0; w < enhanced_seen.size(); ++w) CHECK(enhanced_seen[w] == (w % 2 == 0), "window %zu path", w);
    CHECK(s.enhanced_audio()->stats().blocks > 0, "the enhanced path received the game's commands");
    CHECK(s.enhanced_audio()->engine_stats().frames > 0, "and rendered");
    CHECK(s.audio_status() && s.audio_status()->stats->clears == 0, "no clear");
    std::printf("session: %llu audio commands, %llu enhanced frames, peak %.3f\n",
                static_cast<unsigned long long>(s.enhanced_audio()->stats().blocks),
                static_cast<unsigned long long>(s.enhanced_audio()->engine_stats().frames), static_cast<double>(peak));
}

}  // namespace

int main(int argc, char** argv) {
    queue_control();
    effects_and_channels();
    original_on_standby();
    if (argc > 1) session(argv[1]);
    std::printf("app_enhanced_pipe: %s\n", g_failures ? "FAILED" : "ok");
    return g_failures ? 1 : 0;
}
