// Adapted from Prehistorik 2 Definitive's MIT output_stage_test.cpp.
#include "audio/resampler.hpp"

#include <definitive/sound_stream.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace {
constexpr double input_rate = 1e6 / 119.0;

void check(bool good, const char* message) {
    if (!good)
        throw std::runtime_error(message);
}

std::vector<float> tone(double hz, std::size_t count, double amplitude) {
    std::vector<float> pcm(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto dac = std::lround(128 + 127 * amplitude * std::sin(2 * std::numbers::pi * hz * i / input_rate));
        pcm[i] = float(dac - 128) / 128.f;
    }
    return pcm;
}

std::vector<float> run(pre2::audio::Resampler& source, std::span<const float> pcm, std::size_t block = 168) {
    std::vector<float> output;
    for (std::size_t i = 0; i < pcm.size(); i += block) {
        source.push(pcm.subspan(i, std::min(pcm.size() - i, block)));
        const auto previous = output.size();
        const auto ready = source.available();
        output.resize(previous + ready);
        check(source.pop(std::span(output).subspan(previous)) == ready && !source.available(), "pop count");
    }
    return output;
}

double amplitude(std::span<const float> pcm, double hz, double rate) {
    const double w = 2 * std::numbers::pi * hz / rate;
    const double c = 2 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (float sample : pcm) {
        const double s0 = sample + c * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return 2 * std::hypot(s1 - s2 * std::cos(w), s2 * std::sin(w)) / pcm.size();
}

void blocks() {
    for (const auto rate : {8000u, 11025u, 22050u, 44100u, 48000u, 96000u, 192000u}) {
        pre2::audio::Resampler source(rate);
        constexpr std::size_t count = 168 * 500;
        const std::vector<float> pcm(count, -1.f);
        const auto out = run(source, pcm);
        const auto expected = double(count) * rate / input_rate;
        check(out.size() <= expected + 1 && out.size() >= expected - source.latency_frames() - 2,
              "resampler length and latency");
        check(std::abs(out.back()) < 1e-4f, "DAC silence");
    }

    const auto pcm = tone(1234, 168 * 40, .7);
    pre2::audio::Resampler a(48000), b(48000), c(48000);
    const auto output = run(a, pcm);
    check(output == run(b, pcm, 1) && output == run(c, pcm, 1000), "resampler depends on chunking");
    a.reset();
    a.set_rate_trim_ppm(1000);
    b.reset();
    b.set_rate_trim_ppm(1000);
    const auto trimmed = run(a, pcm);
    check(trimmed == run(b, pcm, 13) && trimmed.size() < output.size(), "rate trim changes samples or wrong direction");
    c.reset();
    const auto skipped = c.push_inaudible(pcm, output.size());
    float last = 0;
    check(skipped + 1 == output.size() && c.pop(std::span(&last, 1)) == 1 && last == output.back(),
          "inaudible phase or junction");
    c.push(pcm);
    c.reset();
    check(c.available() == 0, "reset retained queued PCM");
}

void filters() {
    pre2::audio::Resampler plain(48000);
    const auto sine = run(plain, tone(1000, 168 * 400, .5));
    check(std::abs(amplitude(std::span(sine).subspan(2000), 1000, 48000) - .5 * 127 / 128) < .01,
          "resampled 1 kHz amplitude");
    pre2::audio::Resampler dc(48000);
    const auto silence = run(dc, std::vector<float>(168 * 50, -1));
    check(std::all_of(silence.begin(), silence.end(), [](auto v) { return std::abs(v) < 1e-3f; }),
          "DAC silence startup transient");
    const auto step = run(dc, std::vector<float>(168 * 2000, -.25f));
    check(std::abs(step.back()) < .02f, "DC offset did not decay");

    plain.reset();
    const auto pcm = tone(3000, 168 * 400, .8);
    const auto up = run(plain, pcm);
    const auto up_tail = std::span(up).subspan(4000);
    const auto base = amplitude(up_tail, 3000, 48000);
    check(base > .7 && amplitude(up_tail, input_rate - 3000, 48000) < base * .01, "image rejection");
    pre2::audio::Resampler down(4000);
    // Let the DAC settle at the mean before measuring alias energy.
    run(down, std::vector<float>(168 * 20));
    const auto decimated = run(down, pcm);
    const auto tail = std::span(decimated).subspan(200);
    check(std::all_of(tail.begin(), tail.end(), [](auto v) { return std::abs(v) < .15f; }), "downsample alias");
}
struct Event { std::uint64_t time; int note; };

struct BlockMixer {
    pre2::audio::Resampler resampler{48000};
    std::vector<float> mono;
    void apply(Event event) {
        std::array<float, 168> block{};
        for (std::size_t i = 0; i < block.size(); ++i)
            block[i] = float((i + event.note) % 17) / 8 - 1;
        resampler.push(block);
    }
    void render(def::SoundBlock block) {
        mono.resize(block.frames);
        check(resampler.pop(mono) == block.frames, "committed block mixer underrun");
        for (std::size_t i = 0; i < block.frames; ++i)
            block.effects[i] += mono[i];
    }
};

std::vector<float> run_blocks(std::uint64_t partition) {
    constexpr std::uint64_t period = 168 * 119;
    constexpr auto end = period * 40;
    std::vector<Event> tape{{0, 0}};
    for (int i = 0; i < 40; ++i)
        tape.push_back({i * period, i + 1});
    // Two initial blocks model the client committing after its one-block lookahead.
    auto events = std::span<const Event>(tape);
    def::SoundStream stream(48000, 1, 1'000'000);
    BlockMixer mixer;
    std::vector<float> pcm;
    for (std::uint64_t next = 0; next < end;) {
        next = std::min(end, next + partition);
        const auto boundary = std::upper_bound(events.begin(), events.end(), next,
            [](auto t, const Event& event) { return t < event.time; });
        const auto count = boundary - events.begin();
        const auto block = stream.advance(next, events.first(count), [](auto event) { return event.time; }, mixer);
        pcm.insert(pcm.end(), block.begin(), block.end());
        events = events.subspan(count);
    }
    check(pcm.size() == end * 48000 / 1'000'000, "committed block mixer length");
    return pcm;
}

} // namespace

int main() try {
    blocks();
    filters();
    check(run_blocks(16781) == run_blocks(194025), "committed block output depends on host partitions");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
