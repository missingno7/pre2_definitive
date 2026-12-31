// pre2-audio-render: development aid. Renders N seconds of one song slot (and optional sound
// effect triggers) to a stereo 16-bit WAV file in either audio mode, so the two can be listened
// to and compared.
//
//   pre2-audio-render <game folder> <out.wav> [options]
//     --slot N              resource slot of the song, 0..17 (default 14 = FINAL); -1: no song
//     --seconds S           length (default 20)
//     --mode original|enhanced   (default enhanced)
//     --rate HZ             output sample rate (default 48000)
//     --fx T:ID[:PAN]       a sound effect (0..10) at T seconds, pan -1 (left) .. 1 (right)
//                           (enhanced only; the original is mono); repeatable
//     --music-gain G        0..1, enhanced only
//     --effects-gain G      0..1, enhanced only
//     --no-spatial          enhanced: effects centred
//
// The original mode runs audio::Engine and the same output stage the program uses (resampler,
// DC blocker); the enhanced mode runs audio::EnhancedEngine. Both start the song the way the
// game does (device, song, output start, ready) at time 0.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "audio/enhanced_engine.hpp"
#include <definitive/resampler.hpp>

using namespace pre2;

namespace {

struct Fx {
    double at = 0;
    u16 id = 0;
    float pan = 0;
};

struct Options {
    std::string folder, out;
    int slot = 14;
    double seconds = 20;
    bool enhanced = true;
    u32 rate = 48000;
    std::vector<Fx> fx;
    float music_gain = 1, effects_gain = 1;
    bool spatial = true;
};

LogicalTime at_seconds(double s) { return LogicalTime::from_ns(static_cast<i64>(std::llround(s * 1e9))); }

void put_le(std::vector<u8>& v, u32 x, int bytes) {
    for (int i = 0; i < bytes; ++i) v.push_back(static_cast<u8>(x >> (8 * i)));
}

bool write_wav(const std::string& path, u32 rate, const std::vector<float>& stereo) {
    std::vector<u8> h;
    const u32 data = static_cast<u32>(stereo.size() * 2);
    h.insert(h.end(), {'R', 'I', 'F', 'F'});
    put_le(h, 36 + data, 4);
    h.insert(h.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    put_le(h, 16, 4);
    put_le(h, 1, 2);
    put_le(h, 2, 2);
    put_le(h, rate, 4);
    put_le(h, rate * 4, 4);
    put_le(h, 4, 2);
    put_le(h, 16, 2);
    h.insert(h.end(), {'d', 'a', 't', 'a'});
    put_le(h, data, 4);
    std::vector<u8> body;
    body.reserve(stereo.size() * 2);
    for (float x : stereo) {
        const long v = std::lround(std::clamp(static_cast<double>(x), -1.0, 1.0) * 32767.0);
        put_le(body, static_cast<u32>(static_cast<u16>(static_cast<i16>(v))), 2);
    }
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(h.data(), 1, h.size(), f) == h.size() && std::fwrite(body.data(), 1, body.size(), f) == body.size();
    return std::fclose(f) == 0 && ok;
}

bool parse(int argc, char** argv, Options& o) {
    if (argc < 3) return false;
    o.folder = argv[1];
    o.out = argv[2];
    for (int i = 3; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        const char* v = nullptr;
        if (a == "--no-spatial") o.spatial = false;
        else if (a == "--slot" && (v = next())) o.slot = std::atoi(v);
        else if (a == "--seconds" && (v = next())) o.seconds = std::atof(v);
        else if (a == "--rate" && (v = next())) o.rate = static_cast<u32>(std::atol(v));
        else if (a == "--music-gain" && (v = next())) o.music_gain = static_cast<float>(std::atof(v));
        else if (a == "--effects-gain" && (v = next())) o.effects_gain = static_cast<float>(std::atof(v));
        else if (a == "--mode" && (v = next())) {
            if (std::strcmp(v, "enhanced") == 0) o.enhanced = true;
            else if (std::strcmp(v, "original") == 0) o.enhanced = false;
            else return false;
        } else if (a == "--fx" && (v = next())) {
            Fx fx;
            double pan = 0;
            const int n = std::sscanf(v, "%lf:%hu:%lf", &fx.at, &fx.id, &pan);
            if (n < 2) return false;
            fx.pan = static_cast<float>(pan);
            o.fx.push_back(fx);
        } else {
            return false;
        }
    }
    std::sort(o.fx.begin(), o.fx.end(), [](const Fx& a, const Fx& b) { return a.at < b.at; });
    return o.seconds > 0 && o.rate >= 8000 && o.slot < audio::kSongSlots;
}

std::vector<float> render_original(const audio::EngineAssets& assets, const Options& o) {
    audio::Engine e(assets);
    def::Resampler stage({kAudioSampleRateNumerator, kAudioSampleRateDenominator, o.rate, 0, 5, -1});
    const auto push = [&](const audio::PcmBlock& block) {
        std::array<float, kAudioBlockSamples> normalized;
        std::transform(block.begin(), block.end(), normalized.begin(),
                       [](u8 value) { return (static_cast<float>(value) - 128.f) / 128.f; });
        stage.push(normalized);
    };
    e.apply(audio::Command::device_init(true));
    if (o.slot >= 0) {
        e.apply(audio::Command::song_begin(static_cast<u16>(o.slot)));
        e.apply(audio::Command::song_end(static_cast<u16>(o.slot)));
    }
    const audio::CommandResult st = e.apply(audio::Command::output_start());
    if (st.block) push(*st.block);
    e.apply(audio::Command::output_ready(true));
    const std::size_t want = static_cast<std::size_t>(std::llround(o.seconds * o.rate));
    std::vector<float> mono;
    std::size_t next_fx = 0;
    LogicalTime boundary = kAudioBlock;
    while (mono.size() < want) {
        // commands strictly before the boundary first; one at the boundary instant comes after it
        while (next_fx < o.fx.size() && at_seconds(o.fx[next_fx].at) < boundary) e.apply(audio::Command::sound_effect(o.fx[next_fx++].id));
        const std::optional<audio::PcmBlock> b = e.mix_block();
        if (!b) break;
        push(*b);
        boundary = boundary + kAudioBlock;
        std::vector<float> chunk(stage.available());
        chunk.resize(stage.pop(chunk));
        mono.insert(mono.end(), chunk.begin(), chunk.end());
    }
    mono.resize(std::min(mono.size(), want));
    std::vector<float> stereo;
    stereo.reserve(mono.size() * 2);
    for (float x : mono) {
        stereo.push_back(x);
        stereo.push_back(x);
    }
    return stereo;
}

std::vector<float> render_enhanced(const audio::EngineAssets& assets, const Options& o) {
    audio::EnhancedEngine e(assets, o.rate);
    e.set_music_gain(o.music_gain);
    e.set_effects_gain(o.effects_gain);
    e.set_spatial(o.spatial);
    e.submit(LogicalTime{}, audio::Command::device_init(true));
    if (o.slot >= 0) {
        e.submit(LogicalTime{}, audio::Command::song_begin(static_cast<u16>(o.slot)));
        e.submit(LogicalTime{}, audio::Command::song_end(static_cast<u16>(o.slot)));
    }
    e.submit(LogicalTime{}, audio::Command::output_start());
    e.submit(LogicalTime{}, audio::Command::output_ready(true));
    for (const Fx& fx : o.fx) e.submit(at_seconds(fx.at), audio::Command::sound_effect(fx.id), fx.pan);
    const std::size_t want = static_cast<std::size_t>(std::llround(o.seconds * o.rate));
    std::vector<float> out(want * 2);
    constexpr std::size_t kChunk = 1024;
    for (std::size_t done = 0; done < want; done += kChunk) {
        const std::size_t n = std::min(kChunk, want - done);
        const LogicalDuration covered = LogicalDuration::from_units(static_cast<i64>(n) * (kUnitsPerSecond / static_cast<i64>(o.rate)));
        e.render(std::span<float>(out.data() + 2 * done, 2 * n), covered);
    }
    std::printf("ticks %llu, effects started %llu restarted %llu stolen %llu, limiter acted in %llu frames\n",
                static_cast<unsigned long long>(e.stats().ticks), static_cast<unsigned long long>(e.stats().effects_started),
                static_cast<unsigned long long>(e.stats().effects_restarted), static_cast<unsigned long long>(e.stats().effects_stolen),
                static_cast<unsigned long long>(e.stats().peak_frames_limited));
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    if (!parse(argc, argv, o)) {
        std::fprintf(stderr,
                     "usage: pre2-audio-render <game folder> <out.wav> [--slot N] [--seconds S] [--mode original|enhanced]\n"
                     "       [--rate HZ] [--fx T:ID[:PAN]]... [--music-gain G] [--effects-gain G] [--no-spatial]\n");
        return 2;
    }
    try {
        assets::FolderSource source(o.folder);
        assets::AssetStore store(source);
        const assets::GameAssets& a = store.assets();
        audio::EngineAssets assets;
        assets.sample_bank = std::span<const u8>(a.sound_bank);
        for (const assets::MusicTrack& t : a.music) {
            if (t.slot >= 0 && t.slot < audio::kSongSlots) assets.songs[static_cast<std::size_t>(t.slot)].decoded = std::span<const u8>(t.bytes);
        }
        if (o.slot >= 0 && assets.songs[static_cast<std::size_t>(o.slot)].decoded.empty()) {
            std::fprintf(stderr, "slot %d has no music\n", o.slot);
            return 2;
        }
        const std::vector<float> pcm = o.enhanced ? render_enhanced(assets, o) : render_original(assets, o);
        double peak = 0, energy = 0, sum_l = 0, sum_r = 0;
        for (std::size_t i = 0; i + 1 < pcm.size(); i += 2) {
            peak = std::max({peak, static_cast<double>(std::fabs(pcm[i])), static_cast<double>(std::fabs(pcm[i + 1]))});
            energy += static_cast<double>(pcm[i]) * pcm[i] + static_cast<double>(pcm[i + 1]) * pcm[i + 1];
            sum_l += static_cast<double>(pcm[i]);
            sum_r += static_cast<double>(pcm[i + 1]);
        }
        const double frames = static_cast<double>(pcm.size() / 2);
        std::printf("%s: %.2f s, %u Hz, peak %.3f, rms %.4f, dc %.4f / %.4f\n", o.enhanced ? "enhanced" : "original", frames / o.rate, o.rate, peak,
                    std::sqrt(energy / (2.0 * frames)), sum_l / frames, sum_r / frames);
        if (!write_wav(o.out, o.rate, pcm)) {
            std::fprintf(stderr, "cannot write %s\n", o.out.c_str());
            return 1;
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 0;
}
