// Unit tests of the output stage (no game data needed): rate and length, streaming
// invariance, DC handling, volume, low-pass, image rejection, saturation.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>

#include "audio/output_stage.hpp"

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

constexpr double kInRate = 1e6 / 119.0;

std::vector<u8> tone(double hz, std::size_t n, double amp = 0.5, double center = 128.0) {
    std::vector<u8> v(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double x = center + 127.0 * amp * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / kInRate);
        v[i] = static_cast<u8>(std::lround(x));
    }
    return v;
}

std::vector<float> run(OutputStage& s, const std::vector<u8>& in, std::size_t chunk = 168) {
    std::vector<float> out;
    for (std::size_t i = 0; i < in.size(); i += chunk) {
        const std::size_t n = std::min(chunk, in.size() - i);
        s.push_block(std::span<const u8>(in).subspan(i, n));
        std::vector<float> tmp(s.available());
        s.pop_f32(tmp);
        out.insert(out.end(), tmp.begin(), tmp.end());
    }
    return out;
}

// Amplitude of frequency f in x[from..] (Goertzel, normalised so a unit sine reads 1).
double amplitude(const std::vector<float>& x, std::size_t from, double f, double rate) {
    const double w = 2.0 * std::numbers::pi * f / rate;
    const double c = 2.0 * std::cos(w);
    double s1 = 0, s2 = 0;
    const std::size_t n = x.size() - from;
    for (std::size_t i = 0; i < n; ++i) {
        const double s0 = x[from + i] + c * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    const double re = s1 - s2 * std::cos(w), im = s2 * std::sin(w);
    return 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(n);
}

void test_lengths() {
    for (u32 rate : {8000u, 11025u, 22050u, 44100u, 48000u, 96000u, 192000u}) {
        OutputStage s({rate});
        const std::size_t n_in = 168 * 500;   // 10 s of blocks
        const std::vector<float> out = run(s, std::vector<u8>(n_in, 0x80));
        const double expect = OutputStage::frames_for_input(n_in, rate);
        const double got = static_cast<double>(out.size());
        // lag of at most the filter latency plus rounding
        CHECK(got <= expect + 1 && got >= expect - static_cast<double>(s.latency_frames()) - 2, "rate %u: %g frames, expected about %g (latency %zu)", rate, got, expect, s.latency_frames());
        CHECK(std::abs(expect - 10.0 * 0.0 - 168.0 * 500.0 * rate * 119.0 / 1e6) < 1e-6, "frames_for_input");
    }
    // ten seconds of the block clock: 500.2 blocks/s * 168 samples
    CHECK(std::abs(OutputStage::frames_for_input(168, 48000) - 168.0 * 48000.0 * 119.0 / 1e6) < 1e-9, "block length in frames");
}

void test_chunk_invariance() {
    const std::vector<u8> in = tone(1234.0, 168 * 40, 0.7);
    OutputStage a({48000}), b({48000}), c({48000});
    const auto oa = run(a, in, 168), ob = run(b, in, 1), oc = run(c, in, 1000);
    CHECK(oa == ob && oa == oc, "output depends on the chunking (%zu %zu %zu)", oa.size(), ob.size(), oc.size());
    CHECK(!oa.empty(), "no output");
}

void test_tone_and_dc() {
    OutputConfig cfg;
    cfg.out_rate_hz = 48000;
    cfg.dc_block_hz = 0.0f;
    OutputStage s(cfg);
    const std::size_t n = 168 * 400;
    const auto out = run(s, tone(1000.0, n, 0.5));
    const double amp = amplitude(out, 2000, 1000.0, 48000.0);
    CHECK(std::abs(amp - 0.5 * 127.0 / 128.0) < 0.01, "1 kHz amplitude %g", amp);
    int crossings = 0;
    for (std::size_t i = 2001; i < out.size(); ++i) crossings += (out[i - 1] < 0) != (out[i] < 0);
    const double seconds = static_cast<double>(out.size() - 2000) / 48000.0;
    CHECK(std::abs(crossings / 2.0 / seconds - 1000.0) < 3.0, "frequency %g", crossings / 2.0 / seconds);

    // constant input: output is that constant (rows are normalised), volume scales it
    OutputConfig dc = cfg;
    dc.volume = 0.5f;
    OutputStage d(dc);
    const auto o2 = run(d, std::vector<u8>(168 * 100, 0xA0));
    const float expect = (0xA0 - 128) / 128.0f * 0.5f;
    CHECK(std::abs(o2.back() - expect) < 1e-4f, "constant %g vs %g", o2.back(), expect);

    // 00h silence: no start-up click with the DC blocker (initial state is silence)...
    OutputStage q({48000});
    const auto o3 = run(q, std::vector<u8>(168 * 50, 0));
    float mx = 0;
    for (float v : o3) mx = std::max(mx, std::abs(v));
    CHECK(mx < 1e-3f, "silence not silent: %g", mx);
    // ...and a step to a sustained level decays to zero
    const auto o4 = run(q, std::vector<u8>(168 * 2000, 0x60));
    CHECK(std::abs(o4.back()) < 0.02f, "DC not blocked: %g", o4.back());
}

void test_filters() {
    const std::size_t n = 168 * 400;
    const auto in = tone(3000.0, n, 0.8);
    OutputConfig plain;
    plain.out_rate_hz = 48000;
    OutputStage p(plain);
    const auto op = run(p, in);
    const double a0 = amplitude(op, 4000, 3000.0, 48000.0);
    // imaging: the 8403 - 3000 Hz mirror must be far below the tone
    const double image = amplitude(op, 4000, kInRate - 3000.0, 48000.0);
    CHECK(a0 > 0.7, "3 kHz amplitude %g", a0);
    CHECK(image < a0 * 0.01, "image %g vs tone %g", image, a0);

    OutputConfig lp = plain;
    lp.lowpass_hz = 500.0f;
    OutputStage l(lp);
    const auto ol = run(l, in);
    const double a1 = amplitude(ol, 4000, 3000.0, 48000.0);
    CHECK(a1 < a0 * 0.05, "low-pass attenuation %g -> %g", a0, a1);
    l.set_lowpass(0.0f);
    CHECK(l.config().lowpass_hz == 0.0f, "low-pass off");

    // downsampling to 4 kHz: a 3 kHz tone is above the new Nyquist and must not alias loudly
    OutputConfig ds;
    ds.out_rate_hz = 4000;
    ds.dc_block_hz = 0.0f;
    OutputStage d(ds);
    const auto od = run(d, in);
    double mx = 0;
    for (std::size_t i = 200; i < od.size(); ++i) mx = std::max<double>(mx, std::abs(od[i]));
    CHECK(mx < 0.15, "alias at 4 kHz output: peak %g", mx);
}

void test_s16_and_volume() {
    OutputConfig cfg;
    cfg.out_rate_hz = 44100;
    cfg.volume = 4.0f;
    cfg.dc_block_hz = 0.0f;
    OutputStage s(cfg);
    const std::vector<u8> loud = tone(500.0, 168 * 100, 1.0);
    for (std::size_t i = 0; i < loud.size(); i += 168) s.push_block(std::span<const u8>(loud).subspan(i, 168));
    std::vector<i16> out(s.available());
    CHECK(s.pop_s16(out) == out.size(), "pop count");
    i16 hi = 0, lo = 0;
    for (i16 v : out) { hi = std::max(hi, v); lo = std::min(lo, v); }
    CHECK(hi == 32767 && lo == -32768, "saturation %d %d", hi, lo);
    CHECK(s.available() == 0, "drained");

    // volume ramps instead of stepping
    OutputConfig c2;
    c2.out_rate_hz = 48000;
    c2.dc_block_hz = 0.0f;
    OutputStage v(c2);
    const std::vector<u8> flat(168 * 20, 0xC0);
    v.push_block(flat);
    std::vector<float> a(100);
    v.pop_f32(a);
    v.set_volume(0.0f);
    std::vector<float> b(600);
    v.pop_f32(b);
    float biggest_step = 0;
    for (std::size_t i = 1; i < b.size(); ++i) biggest_step = std::max(biggest_step, std::abs(b[i] - b[i - 1]));
    CHECK(biggest_step < 0.01f && b.back() == 0.0f, "volume step %g, end %g", biggest_step, b.back());
    // reset drops queued audio
    v.push_block(flat);
    v.reset();
    CHECK(v.available() == 0, "reset");
}

}  // namespace

int main() {
    test_lengths();
    test_chunk_invariance();
    test_tone_and_dc();
    test_filters();
    test_s16_and_volume();
    std::printf("output_stage_test: %s\n", g_failures ? "FAILED" : "ok");
    return g_failures ? 1 : 0;
}
