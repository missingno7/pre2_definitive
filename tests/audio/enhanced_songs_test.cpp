// The enhanced engine on the twelve shipped songs: range, determinism, effect storms and that
// it is the same music as the faithful engine plays (the short-time level envelopes of the two
// correlate).
//
// The envelope check. Per tracker tick (19992 us) the root-mean-square level about the block mean
// is taken of the faithful PCM and of the enhanced mono downmix. They cannot be equal (the faithful
// mix is 6-bit, unfiltered, aliased, wraps in 8 bits and loses its fourth channel while an effect
// plays), but both follow the same notes at the same volumes, so the two series correlate. The
// faithful call number k returns the block mixed at tick k - 1, which an enhanced render of the
// k-th block period (tick k - 1 at its start) matches, so the best alignment must be at shift 0 and
// clearly better than at a shift of one block (a tempo or timing error would show there).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "audio/enhanced_engine.hpp"
#include "test_util.hpp"

using namespace audio_test;

namespace {

constexpr u32 kRate = 48000;
constexpr std::size_t kBlockFrames = 960;   // frames per tick at 48 kHz (959.6, rounded: a 0.04 % pitch trim)
constexpr int kSeconds = 40;
// Pearson correlation of the envelopes of the two engines must reach this. The measured values are
// printed (0.75 for BOULA, whose faithful mixer corrupts its own instrument lengths, 0.87..1.00
// for the others); the margin covers the faithful mix's own artefacts.
constexpr double kMinCorrelation = 0.70;
// ... and the alignment at shift 0 must beat the neighbouring shifts by this much.
constexpr double kAlignmentMargin = 0.05;

double rms_about_mean(const float* x, std::size_t n, std::size_t stride) {
    double m = 0;
    for (std::size_t i = 0; i < n; ++i) m += static_cast<double>(x[i * stride]);
    m /= static_cast<double>(n);
    double s = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const double d = static_cast<double>(x[i * stride]) - m;
        s += d * d;
    }
    return std::sqrt(s / static_cast<double>(n));
}

double correlation(const std::vector<double>& a, const std::vector<double>& b, int shift) {
    // a[i] vs b[i + shift]
    double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0;
    long n = 0;
    for (long i = 0; i < static_cast<long>(a.size()); ++i) {
        const long j = i + shift;
        if (j < 0 || j >= static_cast<long>(b.size())) continue;
        const double x = a[static_cast<std::size_t>(i)], y = b[static_cast<std::size_t>(j)];
        sa += x;
        sb += y;
        saa += x * x;
        sbb += y * y;
        sab += x * y;
        ++n;
    }
    const double cov = sab / static_cast<double>(n) - (sa / static_cast<double>(n)) * (sb / static_cast<double>(n));
    const double va = saa / static_cast<double>(n) - (sa / static_cast<double>(n)) * (sa / static_cast<double>(n));
    const double vb = sbb / static_cast<double>(n) - (sb / static_cast<double>(n)) * (sb / static_cast<double>(n));
    return va > 0 && vb > 0 ? cov / std::sqrt(va * vb) : 0.0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: audio_enhanced_songs <game data dir>\n");
        return 2;
    }
    GameAudio g;
    load_game_audio(argv[1], g);
    const std::size_t blocks = static_cast<std::size_t>(kSeconds * 1'000'000.0 / 19'992.0);

    std::printf("%-13s %8s %8s %6s  %s\n", "song", "peak", "rms", "limit%", "envelope correlation, enhanced block i vs faithful block i + shift");
    for (std::size_t slot = 0; slot < kSongSlots; ++slot) {
        if (!kSongFiles[slot]) continue;
        const char* name = kSongFiles[slot];

        Engine f(g.assets);
        EnhancedEngine e(g.assets, kRate);
        auto both = [&](const Command& c) {
            f.apply(c);
            e.submit(LogicalTime{}, c);
        };
        both(Command::device_init(true));
        for (const Command& c : start_song(static_cast<u16>(slot))) both(c);

        std::vector<double> env_f, env_e;
        std::vector<float> chunk(2 * kBlockFrames);
        std::vector<float> mono(kBlockFrames);
        double peak = 0, energy = 0;
        std::size_t samples = 0;
        for (std::size_t k = 0; k < blocks; ++k) {
            const std::optional<PcmBlock> b = f.mix_block();
            if (!b) { std::printf("%s: faithful chain stopped\n", name); ++g_failures; break; }
            std::vector<float> pcm(b->begin(), b->end());
            env_f.push_back(rms_about_mean(pcm.data(), pcm.size(), 1));
            e.render(chunk, kAudioBlock);
            for (std::size_t i = 0; i < kBlockFrames; ++i) mono[i] = 0.5f * (chunk[2 * i] + chunk[2 * i + 1]);
            env_e.push_back(rms_about_mean(mono.data(), mono.size(), 1));
            for (float x : chunk) {
                CHECK(std::isfinite(x), "%s: non-finite", name);
                peak = std::max(peak, static_cast<double>(std::fabs(x)));
                energy += static_cast<double>(x) * static_cast<double>(x);
                ++samples;
            }
        }
        const double rms = std::sqrt(energy / static_cast<double>(samples));
        CHECK(peak <= 1.0, "%s: peak %f", name, peak);
        CHECK(rms > 0.01, "%s: nearly silent (rms %f)", name, rms);

        std::printf("%-13s %8.3f %8.4f %5.2f%% ", name, peak, rms,
                    100.0 * static_cast<double>(e.stats().peak_frames_limited) / static_cast<double>(e.stats().frames));
        std::string line;
        double at[7] = {};
        for (int s = -3; s <= 3; ++s) {
            at[s + 3] = correlation(env_e, env_f, s);
            char t[32];
            std::snprintf(t, sizeof t, " %+.3f", at[s + 3]);
            line += t;
        }
        std::printf("shift -3..+3:%s\n", line.c_str());
        CHECK(at[3] >= kMinCorrelation, "%s: envelope correlation %.3f below %.2f", name, at[3], kMinCorrelation);
        CHECK(at[3] > at[2] + kAlignmentMargin && at[3] > at[4] + kAlignmentMargin, "%s: the envelopes are not aligned to the tick", name);

        // determinism on a second engine (the first 3 s), and an effect storm on top of the song
        {
            EnhancedEngine a(g.assets, kRate), b(g.assets, kRate);
            for (EnhancedEngine* x : {&a, &b}) {
                x->submit(LogicalTime{}, Command::device_init(true));
                for (const Command& c : start_song(static_cast<u16>(slot))) x->submit(LogicalTime{}, c);
                for (int i = 0; i < 400; ++i)
                    x->submit(LogicalTime{} + microseconds(100'000 + i * 6'000), Command::sound_effect(static_cast<u16>(i % 11)),
                              static_cast<float>((i * 7) % 21 - 10) / 10.0f);
            }
            std::vector<float> oa(2 * 960), ob(2 * 960);
            float p = 0;
            for (int k = 0; k < 150; ++k) {
                a.render(oa, kAudioBlock);
                b.render(ob, kAudioBlock);
                CHECK(oa == ob, "%s: runs differ in block %d", name, k);
                for (float x : oa) {
                    CHECK(std::isfinite(x), "%s: storm non-finite", name);
                    p = std::max(p, std::fabs(x));
                }
            }
            CHECK(p <= 1.0f, "%s: storm peak %f", name, static_cast<double>(p));
        }
    }
    std::printf("audio_enhanced_songs: %s\n", g_failures ? "FAILED" : "ok");
    return g_failures ? 1 : 0;
}
