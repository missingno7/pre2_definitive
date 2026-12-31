// The enhanced engine's rendering, on a synthetic song and effect bank (no game files): gating,
// command and tick timing to the frame, determinism, chunking invariance, ranges, pan law, gains,
// the voice pool, independence of music and effects, de-clicking, interpolation quality and
// tick drift.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>
#include <definitive/music_stream.hpp>

#include "audio/enhanced_engine.hpp"
#include "test_util.hpp"

using namespace audio_test;

namespace {

constexpr u32 kRate = 48000;
constexpr double kFrameUs = 1e6 / kRate;

struct Rig {
    std::vector<u8> bank = synth_bank();
    std::vector<u8> module;
    EngineAssets assets;
    Rig() : module(synth_module({0, 0}, {{0, 0, 0, {428, 1, 0, 0}}, {0, 0, 1, {339, 1, 0, 0}}, {0, 4, 3, {428, 2, 0, 0}}, {0, 8, 2, {320, 1, 0, 0}}})) {
        assets.sample_bank = bank;
        assets.songs[1].decoded = module;
        assets.songs[2].decoded = module;
    }
};

void submit_start(EnhancedEngine& e, LogicalTime at, u16 slot = 1) {
    e.submit(at, Command::device_init(true));
    for (const Command& c : start_song(slot)) e.submit(at, c);
}

LogicalTime at_us(i64 us) { return LogicalTime{} + microseconds(us); }

// Renders `frames` frames in chunks of `chunk` (the last may be shorter).
std::vector<float> render_frames(EnhancedEngine& e, std::size_t frames, std::size_t chunk = 960) {
    std::vector<float> out(frames * 2);
    for (std::size_t done = 0; done < frames; done += chunk) {
        const std::size_t n = std::min(chunk, frames - done);
        e.render(std::span<float>(out.data() + 2 * done, 2 * n), frames_to_time(n, kRate));
    }
    return out;
}

bool all_zero(const std::vector<float>& v, std::size_t from, std::size_t to) {
    for (std::size_t i = 2 * from; i < 2 * to && i < v.size(); ++i)
        if (v[i] != 0.0f) return false;
    return true;
}

std::size_t first_nonzero(const std::vector<float>& v) {
    for (std::size_t i = 0; i < v.size(); ++i)
        if (v[i] != 0.0f) return i / 2;
    return v.size() / 2;
}

float peak(const std::vector<float>& v, std::size_t from = 0, std::size_t to = ~std::size_t{0}) {
    float p = 0;
    for (std::size_t i = 2 * from; i < v.size() && i < 2 * to; ++i) {
        CHECK(std::isfinite(v[i]), "non-finite sample at %zu", i);
        p = std::max(p, std::fabs(v[i]));
    }
    return p;
}

double rms_of(const std::vector<float>& v, std::size_t ch, std::size_t from, std::size_t to) {
    double s = 0;
    for (std::size_t f = from; f < to; ++f) s += static_cast<double>(v[2 * f + ch]) * static_cast<double>(v[2 * f + ch]);
    return std::sqrt(s / static_cast<double>(to - from));
}

// The chunking of the same commands changes nothing, and neither does repetition.
void test_determinism_and_chunking() {
    Rig rig;
    auto run = [&](const std::vector<std::size_t>& chunks) {
        EnhancedEngine e(rig.assets, kRate);
        submit_start(e, LogicalTime{});
        for (int i = 0; i < 40; ++i) e.submit(at_us(100'000 + i * 37'123), Command::sound_effect(static_cast<u16>(i % 11)), static_cast<float>((i % 5) - 2) / 2.0f);
        std::vector<float> out;
        std::size_t total = 0, ci = 0;
        while (total < kRate * 2) {
            const std::size_t n = std::min(chunks[ci++ % chunks.size()], kRate * 2 - total);
            std::vector<float> c(2 * n);
            e.render(c, frames_to_time(n, kRate));
            out.insert(out.end(), c.begin(), c.end());
            total += n;
        }
        return out;
    };
    const std::vector<float> a = run({960});
    const std::vector<float> b = run({960});
    CHECK(a == b, "two identical runs differ");
    const std::vector<float> c = run({137, 2000, 1, 959, 4096, 333, 17, 1800});
    CHECK(a.size() == c.size(), "sizes");
    double worst = 0;
    for (std::size_t i = 0; i < a.size(); ++i) worst = std::max(worst, static_cast<double>(std::fabs(a[i] - c[i])));
    CHECK(worst < 1e-4, "chunking changes the audio by %g", worst);
    std::printf("  chunking: max difference %g over %zu samples, peak %.3f\n", worst, a.size(), static_cast<double>(peak(a)));
    CHECK(peak(a) > 0.05f && peak(a) <= 1.0f, "peak %f", static_cast<double>(peak(a)));
}

// Silence exactly where the original is silent.
void test_gating() {
    Rig rig;
    {   // nothing submitted
        EnhancedEngine e(rig.assets, kRate);
        CHECK(all_zero(render_frames(e, 4800), 0, 4800), "silent engine not silent");
    }
    {   // effects and a song before the device exists, and a device without the chain
        EnhancedEngine e(rig.assets, kRate);
        e.submit(at_us(0), Command::sound_effect(0));
        e.submit(at_us(1000), Command::song_begin(1));
        e.submit(at_us(1000), Command::song_end(1));
        e.submit(at_us(1000), Command::output_start());   // no device: ignored
        e.submit(at_us(1000), Command::output_ready(true));
        CHECK(all_zero(render_frames(e, 4800), 0, 4800), "sound without a device");
        e.submit(at_us(200'000), Command::device_init(true));
        e.submit(at_us(200'000), Command::sound_effect(0));
        const std::vector<float> o = render_frames(e, 24000);
        CHECK(all_zero(o, 0, 24000), "a device without the chain is audible");
        CHECK(!e.running(), "running without OutputStart");
    }
    {   // F3 off: the chain stops at the next boundary; F3 on and OutputStart bring it back
        EnhancedEngine e(rig.assets, kRate);
        submit_start(e, at_us(0));
        e.submit(at_us(500'000), Command::output_toggle(false));
        e.submit(at_us(1'500'000), Command::output_toggle(true));
        e.submit(at_us(1'500'000), Command::output_start());
        const std::vector<float> o = render_frames(e, kRate * 3);
        CHECK(peak(o, 0, 24000) > 0.01f, "no music before F3");
        // the stop boundary is at most one block after the toggle; the gate fades in 5 ms
        const std::size_t silent_from = static_cast<std::size_t>((500'000 + 19'992 + 5'500) / kFrameUs);
        const std::size_t silent_to = static_cast<std::size_t>(1'500'000 / kFrameUs);
        CHECK(all_zero(o, silent_from, silent_to), "audible with F3 off");
        CHECK(peak(o, silent_to + 3000, kRate * 3) > 0.01f, "music did not come back");
        const std::size_t pre = static_cast<std::size_t>(500'000 / kFrameUs);
        CHECK(peak(o, pre, silent_from) > 0.0f, "no fade tail");
    }
    {   // a song change: the readiness gate and the restart
        EnhancedEngine e(rig.assets, kRate);
        submit_start(e, at_us(0));
        e.submit(at_us(300'000), Command::song_begin(2));
        e.submit(at_us(300'000), Command::song_end(2));
        e.submit(at_us(900'000), Command::output_start());
        e.submit(at_us(900'000), Command::output_ready(true));
        const std::vector<float> o = render_frames(e, kRate * 2);
        const std::size_t a = static_cast<std::size_t>((300'000 + 19'992 + 5'500) / kFrameUs);
        const std::size_t b = static_cast<std::size_t>(900'000 / kFrameUs);
        CHECK(all_zero(o, a, b), "audible while the song loads");
        CHECK(peak(o, b + 3000, kRate * 2) > 0.01f, "silent after the song loaded");
        CHECK(e.tracker_view().song_loaded, "no song");
    }
    {   // /B: the music path off, effects only
        EnhancedEngine e(rig.assets, kRate);
        e.submit(at_us(0), Command::device_init(false));
        e.submit(at_us(0), Command::output_ready(true));
        e.submit(at_us(0), Command::output_start());
        e.submit(at_us(0), Command::song_end(1));
        e.submit(at_us(100'000), Command::sound_effect(0));
        const std::vector<float> o = render_frames(e, kRate / 2);
        CHECK(all_zero(o, 0, static_cast<std::size_t>(100'000 / kFrameUs)), "music with /B");
        CHECK(peak(o, 6000, 20000) > 0.01f, "no effect with /B");
        CHECK(e.stats().ticks == 0, "tracker ran with /B");
    }
    {   // a slot without music is rejected: the old song keeps its place
        EnhancedEngine e(rig.assets, kRate);
        submit_start(e, at_us(0));
        e.submit(at_us(300'000), Command::song_end(5));
        render_frames(e, kRate / 2);
        CHECK(e.tracker_view().song_loaded, "song lost");
    }
}

void test_music_replacement() {
    Rig rig;
    def::PackSound track(kRate, std::vector<std::int16_t>(kRate));
    track.channels = 2;
    track.loop_start = kRate / 4;
    for (std::size_t frame = 0; frame < track.frames(); ++frame) {
        track.pcm[2 * frame] = frame % 100 < 50 ? 8192 : -8192;
        if (frame >= *track.loop_start) track.pcm[2 * frame + 1] = -track.pcm[2 * frame];
    }

    EnhancedEngine e(rig.assets, kRate);
    MusicReplacements packs{};
    packs[1] = &track;
    e.use_music(packs);
    submit_start(e, at_us(0));
    e.submit(at_us(800'000), Command::output_toggle(false));
    e.submit(at_us(1'500'000), Command::output_toggle(true));
    e.submit(at_us(1'500'000), Command::output_start());
    for (const auto& command : start_song(1)) e.submit(at_us(2'000'000), command);
    const auto out = render_frames(e, 3 * kRate);
    CHECK(first_nonzero(out) == 960, "pack music missed the first tracker boundary");
    CHECK(rms_of(out, 1, 2000, 10000) == 0, "native music leaked into the pack intro");
    CHECK(rms_of(out, 1, 30000, 36000) > 0.1, "pack did not loop past the intro");
    CHECK(all_zero(out, kRate, kRate * 3 / 2), "pack audible with F3 off");
    CHECK(rms_of(out, 1, 74000, 78000) > 0.1, "pack restarted at the intro after F3");
    CHECK(rms_of(out, 1, 100000, 104000) < 0.001, "song activation skipped the pack intro");
}

// Commands and tracker ticks land on the frame their instant falls in, however the time is chunked.
void test_timing() {
    Rig rig;
    for (const std::size_t chunk : {std::size_t{960}, std::size_t{333}, std::size_t{1}, std::size_t{7001}}) {
        {   // an effect at 20.007 ms: the first frame that starts at or after it is ceil(960.336) = 961
            EnhancedEngine e(rig.assets, kRate);
            e.submit(at_us(0), Command::device_init(true));
            e.submit(at_us(0), Command::output_ready(true));
            e.submit(at_us(0), Command::output_start());
            e.submit(LogicalTime{} + LogicalDuration::from_ns(20'007'000), Command::sound_effect(0));
            const std::vector<float> o = render_frames(e, 4000, chunk);
            CHECK(first_nonzero(o) == 961, "effect starts at frame %zu (chunk %zu), expected 961", first_nonzero(o), chunk);
        }
        {   // the first tick is one block after OutputStart: 19.992 ms = 959.616 frames -> 960
            EnhancedEngine e(rig.assets, kRate);
            submit_start(e, LogicalTime{});
            const std::vector<float> o = render_frames(e, 4000, chunk);
            CHECK(first_nonzero(o) == 960, "music starts at frame %zu (chunk %zu), expected 960", first_nonzero(o), chunk);
        }
        {   // OutputStart later: the chain's phase follows it
            EnhancedEngine e(rig.assets, kRate);
            e.submit(at_us(0), Command::device_init(true));
            e.submit(at_us(0), Command::song_begin(1));
            e.submit(at_us(0), Command::song_end(1));
            e.submit(at_us(0), Command::output_ready(true));
            e.submit(at_us(10'000), Command::output_start());   // ticks at 10 + k * 19.992 ms
            const std::vector<float> o = render_frames(e, 4000, chunk);
            const std::size_t expect = static_cast<std::size_t>(std::ceil((10'000.0 + 19'992.0) / kFrameUs));
            CHECK(first_nonzero(o) == expect, "music starts at frame %zu (chunk %zu), expected %zu", first_nonzero(o), chunk, expect);
        }
    }
    // a command behind the cursor is applied at the next render's first frame and counted
    EnhancedEngine e(rig.assets, kRate);
    e.submit(at_us(0), Command::device_init(true));
    e.submit(at_us(0), Command::output_ready(true));
    e.submit(at_us(0), Command::output_start());
    render_frames(e, 4800);
    e.submit(at_us(10'000), Command::sound_effect(0));
    const std::vector<float> o = render_frames(e, 480);
    CHECK(e.stats().late_commands == 1, "late commands %llu", static_cast<unsigned long long>(e.stats().late_commands));
    CHECK(first_nonzero(o) == 0, "late effect starts at frame %zu", first_nonzero(o));
}

void test_pan_and_gains() {
    Rig rig;
    auto level = [&](float pan, bool spatial, float effects_gain, float music_gain) {
        EnhancedEngine e(rig.assets, kRate);
        e.set_spatial(spatial);
        e.set_effects_gain(effects_gain);
        e.set_music_gain(music_gain);
        e.submit(at_us(0), Command::device_init(true));
        e.submit(at_us(0), Command::output_ready(true));
        e.submit(at_us(0), Command::output_start());
        e.submit(at_us(2'000), Command::sound_effect(3), pan);   // a 525 Hz square wave for 0.79 s
        const std::vector<float> o = render_frames(e, 12000);
        return std::array<double, 2>{rms_of(o, 0, 8000, 10000), rms_of(o, 1, 8000, 10000)};
    };
    // The levels are compared with the centred one: left = centre * sqrt2 * cos(theta), right =
    // centre * sqrt2 * sin(theta), theta = (pan + 1) * pi / 4.
    const auto centre = level(0.0f, true, 1.0f, 1.0f);
    CHECK(centre[0] > 0.03 && std::fabs(centre[0] - centre[1]) < 1e-6 * centre[0], "centre %f %f", centre[0], centre[1]);
    // the effect's level is the voice gain times its amplitude (0.25), a little less after the
    // kernel's cutoff rounds the square wave's corners
    CHECK(centre[0] > 0.55 * 0.25 * 0.97 && centre[0] < 0.55 * 0.25 * 1.001, "centre level %f", centre[0]);
    const double power0 = centre[0] * centre[0] + centre[1] * centre[1];
    for (const float pan : {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f, 3.0f, -3.0f}) {
        const auto lr = level(pan, true, 1.0f, 1.0f);
        const float p = std::clamp(pan, -1.0f, 1.0f);
        const double theta = (static_cast<double>(p) + 1.0) * std::numbers::pi / 4.0;
        const double l = centre[0] * std::numbers::sqrt2 * std::cos(theta), r = centre[1] * std::numbers::sqrt2 * std::sin(theta);
        CHECK(std::fabs(lr[0] - l) < 3e-3 * centre[0], "pan %.1f left %f expected %f", static_cast<double>(pan), lr[0], l);
        CHECK(std::fabs(lr[1] - r) < 3e-3 * centre[0], "pan %.1f right %f expected %f", static_cast<double>(pan), lr[1], r);
        CHECK(std::fabs(lr[0] * lr[0] + lr[1] * lr[1] - power0) < 0.01 * power0, "constant power at pan %.1f", static_cast<double>(pan));
    }
    CHECK(level(-1.0f, true, 1, 1)[1] < 1e-6 && level(1.0f, true, 1, 1)[0] < 1e-6, "hard pan leaks");
    const auto off = level(-1.0f, false, 1.0f, 1.0f);
    CHECK(std::fabs(off[0] - centre[0]) < 1e-6 && std::fabs(off[1] - centre[1]) < 1e-6, "spatial off is not centred");
    const auto half = level(0.0f, true, 0.5f, 1.0f);
    CHECK(std::fabs(half[0] - 0.5 * centre[0]) < 1e-3 * centre[0], "effects gain 0.5: %f vs %f", half[0], centre[0]);
    const auto none = level(0.0f, true, 0.0f, 1.0f);
    // (the DC blocker still rings out the 15 ms gain ramp's step a little)
    CHECK(none[0] < 0.01 * centre[0] && none[1] < 0.01 * centre[0], "effects gain 0 not silent: %g", none[0]);

    // music gain: 0 silences the music exactly, 0.5 halves it (the limiter is not engaged)
    auto music = [&](float gain) {
        EnhancedEngine e(rig.assets, kRate);
        e.set_music_gain(gain);
        submit_start(e, LogicalTime{});
        return render_frames(e, 24000);
    };
    const std::vector<float> m1 = music(1.0f), m0 = music(0.0f), mh = music(0.5f);
    CHECK(all_zero(m0, 1000, 24000), "music gain 0 is audible");
    double d = 0;
    for (std::size_t i = 2 * 3000; i < m1.size(); ++i) d = std::max(d, static_cast<double>(std::fabs(mh[i] - 0.5f * m1[i])));
    CHECK(d < 1e-5, "music gain 0.5 off by %g", d);
}

void test_pool_and_independence() {
    Rig rig;
    {   // restart of the same id, overlap of different ids, replacement of the oldest
        EnhancedEngine e(rig.assets, kRate);
        e.submit(at_us(0), Command::device_init(true));
        e.submit(at_us(0), Command::output_ready(true));
        e.submit(at_us(0), Command::output_start());
        e.submit(at_us(1000), Command::sound_effect(2));
        e.submit(at_us(11'000), Command::sound_effect(2));
        render_frames(e, 2400);
        CHECK(e.stats().effects_started == 1 && e.stats().effects_restarted == 1 && e.stats().effects_stolen == 0, "restart: %llu %llu %llu",
              static_cast<unsigned long long>(e.stats().effects_started), static_cast<unsigned long long>(e.stats().effects_restarted),
              static_cast<unsigned long long>(e.stats().effects_stolen));
    }
    {
        EnhancedEngine e(rig.assets, kRate);
        e.submit(at_us(0), Command::device_init(true));
        e.submit(at_us(0), Command::output_ready(true));
        e.submit(at_us(0), Command::output_start());
        i64 t = 1000;
        for (u16 id = 0; id <= 10; ++id) e.submit(at_us(t += 500), Command::sound_effect(id));   // 6 has no data
        render_frames(e, 4800);
        CHECK(e.stats().effects_started == static_cast<u64>(kEffectVoices) && e.stats().effects_stolen == static_cast<u64>(10 - kEffectVoices),
              "pool: started %llu stolen %llu",
              static_cast<unsigned long long>(e.stats().effects_started), static_cast<unsigned long long>(e.stats().effects_stolen));
    }
    {   // an effect does not take a music channel: music + effect = music + effect alone
        auto run = [&](bool music, bool effect) {
            EnhancedEngine e(rig.assets, kRate);
            e.submit(at_us(0), Command::device_init(true));
            if (music) {
                e.submit(at_us(0), Command::song_begin(1));
                e.submit(at_us(0), Command::song_end(1));
            }
            e.submit(at_us(0), Command::output_ready(true));
            e.submit(at_us(0), Command::output_start());
            if (effect) {
                e.submit(at_us(130'000), Command::sound_effect(0), -0.5f);
                e.submit(at_us(250'000), Command::sound_effect(5), 0.7f);
            }
            return render_frames(e, 24000);
        };
        const std::vector<float> both = run(true, true), m = run(true, false), fx = run(false, true);
        double worst = 0;
        for (std::size_t i = 0; i < both.size(); ++i) worst = std::max(worst, static_cast<double>(std::fabs(both[i] - m[i] - fx[i])));
        CHECK(worst < 1e-5, "music and effects are not independent: %g", worst);
        CHECK(peak(m, 4800) > 0.02f && peak(fx) > 0.01f, "test signals too weak");
    }
}

void test_declick() {
    Rig rig;
    EnhancedEngine e(rig.assets, kRate);
    submit_start(e, LogicalTime{});
    const std::vector<float> o = render_frames(e, 3000);
    // the first note starts at frame 960 with the full-scale square wave of the instrument
    // (the ramp takes 0.4 ms = 19 frames: the first frame holds at most 1/19 of the level)
    float early = 0, later = 0;
    for (std::size_t f = 1100; f < 1400; ++f) later = std::max(later, std::fabs(o[2 * f]) + std::fabs(o[2 * f + 1]));
    early = std::fabs(o[2 * 960]) + std::fabs(o[2 * 960 + 1]);
    CHECK(early < later * 0.12f && later > 0.1f, "note start is not ramped: first frame %.4f later %.4f", static_cast<double>(early), static_cast<double>(later));
}

// The interpolator: a tone survives, and its images (the tone mirrored about the 8403 Hz source
// rate) are far down.
void test_interpolation_quality() {
    std::vector<u8> bank = synth_bank();
    const double f0 = 1000.0, src = 1e6 / 119.0;
    for (std::size_t i = 0; i < kSfxLengths[0]; ++i)
        bank[i] = static_cast<u8>(static_cast<i8>(std::lround(100.0 * std::sin(2.0 * std::numbers::pi * f0 * static_cast<double>(i) / src))));
    Rig rig;
    rig.assets.sample_bank = bank;
    for (const u32 rate : {32000u, 44100u, 48000u, 96000u}) {
        EnhancedEngine e(rig.assets, rate);
        e.submit(at_us(0), Command::device_init(true));
        e.submit(at_us(0), Command::output_ready(true));
        e.submit(at_us(0), Command::output_start());
        e.submit(at_us(1'000), Command::sound_effect(0));
        const std::size_t n = rate / 4;
        std::vector<float> o(2 * n);
        e.render(o, frames_to_time(n, rate));
        // Goertzel with a Hann window over frames [n/8, 5n/8)
        auto level = [&](double hz) {
            double re = 0, im = 0;
            const std::size_t a = n / 8, len = n / 2;
            for (std::size_t i = 0; i < len; ++i) {
                const double win = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(len));
                const double x = static_cast<double>(o[2 * (a + i)]) * win;
                const double ph = 2.0 * std::numbers::pi * hz * static_cast<double>(a + i) / rate;
                re += x * std::cos(ph);
                im += x * std::sin(ph);
            }
            return 2.0 * std::sqrt(re * re + im * im) / (0.5 * static_cast<double>(len));
        };
        const double tone = level(f0);
        const double image = level(src - f0);
        const double image2 = level(src + f0);
        const double expect = 0.55 * std::numbers::sqrt2 * std::cos(std::numbers::pi / 4) * (100.0 / 128.0);
        CHECK(std::fabs(tone - expect) < 0.02 * expect, "%u Hz: tone %.4f expected %.4f", rate, tone, expect);
        CHECK(image < tone * 1e-3 && image2 < tone * 1e-3, "%u Hz: images %.2e %.2e of %.4f (%.0f dB)", rate, image, image2, tone, 20 * std::log10(std::max(image, 1e-12) / tone));
        std::printf("  %u Hz: tone %.4f, image at %.0f Hz %.0f dB, at %.0f Hz %.0f dB\n", rate, tone, src - f0,
                    20 * std::log10(std::max(image, 1e-12) / tone), src + f0, 20 * std::log10(std::max(image2, 1e-12) / tone));
    }
}

// After a long run the tick count is the faithful engine's, however the frames are chunked.
void test_no_drift() {
    Rig rig;
    EnhancedEngine e(rig.assets, kRate);
    submit_start(e, LogicalTime{});
    Engine f(rig.assets);
    f.apply(Command::device_init(true));
    for (const Command& c : start_song(1)) f.apply(c);
    // chunks of 100 ms of logical time, covered by slightly different frame counts (device drift)
    std::vector<float> buf;
    LogicalTime t{};
    u64 seed = 12345;
    for (int i = 0; i < 600; ++i) {   // 60 s
        seed = seed * 6364136223846793005ull + 1442695040888963407ull;
        const std::size_t n = 4800 + (seed >> 33) % 9 - 4;   // +-4 frames per 100 ms (+-830 ppm)
        buf.assign(2 * n, 0.0f);
        const LogicalDuration cover = LogicalDuration::from_ns(100'000'000);
        e.render(buf, cover);
        t = t + cover;
        for (float x : buf) CHECK(std::isfinite(x) && std::fabs(x) <= 1.0f, "sample %f", static_cast<double>(x));
    }
    u64 faithful_ticks = 0;
    LogicalTime b = kAudioBlock;
    while (b < t) {
        f.mix_block();
        ++faithful_ticks;
        b = b + kAudioBlock;
    }
    CHECK(e.stats().ticks == faithful_ticks, "ticks %llu vs faithful %llu", static_cast<unsigned long long>(e.stats().ticks),
          static_cast<unsigned long long>(faithful_ticks));
    CHECK(e.time() == t, "cursor");
    std::printf("  60 s: %llu ticks (faithful %llu)\n", static_cast<unsigned long long>(e.stats().ticks), static_cast<unsigned long long>(faithful_ticks));
}

void test_effect_storm() {
    Rig rig;
    EnhancedEngine e(rig.assets, kRate);
    submit_start(e, LogicalTime{});
    for (int i = 0; i < 3000; ++i) e.submit(at_us(50'000 + i * 700LL), Command::sound_effect(static_cast<u16>(i % 11)), static_cast<float>((i * 37) % 21 - 10) / 10.0f);
    // a song change in the middle of the storm
    const std::vector<float> o = render_frames(e, kRate * 3);
    const float p = peak(o);
    CHECK(p <= 1.0f && p > 0.2f, "storm peak %f", static_cast<double>(p));
    std::printf("  effect storm: peak %.3f, limiter acted in %llu frames, %llu stolen\n", static_cast<double>(p),
                static_cast<unsigned long long>(e.stats().peak_frames_limited), static_cast<unsigned long long>(e.stats().effects_stolen));
}

}  // namespace

int main() {
    std::printf("determinism and chunking\n");
    test_determinism_and_chunking();
    std::printf("gating\n");
    test_gating();
    test_music_replacement();
    std::printf("timing\n");
    test_timing();
    std::printf("pan and gains\n");
    test_pan_and_gains();
    std::printf("pool and independence\n");
    test_pool_and_independence();
    std::printf("de-click\n");
    test_declick();
    std::printf("interpolation\n");
    test_interpolation_quality();
    std::printf("effect storm\n");
    test_effect_storm();
    std::printf("drift\n");
    test_no_drift();
    std::printf("audio_enhanced_render: %s\n", g_failures ? "FAILED" : "ok");
    return g_failures ? 1 : 0;
}
