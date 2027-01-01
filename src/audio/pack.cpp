#include "audio/pack.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <tuple>

#include "audio/enhanced_engine.hpp"

namespace pre2::audio {
namespace {

constexpr int rate = 48000;
constexpr std::array<const char*, audio::kSongSlots> names{
    "title", "password", "map", "presentation", "ice", nullptr, nullptr, nullptr, nullptr,
    "mines", "mystery", nullptr, nullptr, "monster", "final", "bravo", "kool", "boula"
};

std::pair<u64, u64> loop_ticks(std::span<const u8> bytes) {
    const audio::Module module(bytes);
    audio::Sequencer score(module);
    std::map<std::tuple<u16, u16, u8>, u64> visited;
    // Guard a damaged module with no recurring row. Stock tunes return.
    for (u64 tick = 1; tick <= 1'000'000; ++tick) {
        const auto key = std::tuple{score.state().order, score.state().row, score.state().speed};
        if (!score.tick()) continue;
        const auto [first, fresh] = visited.try_emplace(key, tick);
        if (!fresh) return {first->second, tick};
    }
    throw std::runtime_error("Music has no recurring tracker row");
}

def::PackMusicCapture capture(std::span<const u8> bank, std::span<const u8> bytes, unsigned slot) {
    const auto [first, end] = loop_ticks(bytes);
    const auto frame = [](u64 tick) {
        return (tick * kAudioBlock.to_ns() * rate + 999'999'999) / 1'000'000'000;
    };
    const u64 length = frame(end);
    audio::EngineAssets source;
    source.sample_bank = bank;
    source.songs[slot].decoded = bytes;
    audio::EnhancedEngine mixer(source, rate);
    for (const auto& command : {audio::Command::device_init(true), audio::Command::song_begin(u16(slot)),
                                audio::Command::song_end(u16(slot)), audio::Command::output_ready(true),
                                audio::Command::output_start()})
        mixer.submit({}, command);

    def::PackMusicCapture result;
    result.where = "Original tracker through its first row return, rendered by the stereo mixer";
    auto& sound = result.sound;
    sound.rate = rate;
    sound.channels = 2;
    sound.loop_start = frame(first);
    sound.pcm.reserve(static_cast<std::size_t>(length) * 2);
    std::array<float, 4096> pcm;
    const auto time = [](u64 index) {
        return LogicalDuration::from_ns(static_cast<i64>(index * 1'000'000'000 / rate));
    };
    for (u64 from = 0; from < length;) {
        const auto count = std::min<u64>(pcm.size() / 2, length - from);
        auto block = std::span(pcm).first(count * 2);
        mixer.render(block, time(from + count) - time(from));
        for (const auto sample : block)
            sound.pcm.push_back(std::int16_t(std::lround(std::clamp(sample, -1.0f, 1.0f) * 32767)));
        from += count;
    }
    return result;
}

}

void declare_audio(def::PackCatalog& catalog, const EngineAssets& assets) {
    constexpr std::array effects{"bomb", "hurt", "kill", "bounce", "bonus", "club-swing",
                                "empty", "death-bounce", "pickup", "creature-hurts", "throw"};
    std::size_t offset = 0;
    for (unsigned id = 0; id < effects.size(); ++id) {
        const auto length = kSfxLengths[id];
        if (!length) continue;
        if (offset + length > assets.sample_bank.size()) throw std::runtime_error("Incomplete effect bank");
        def::PackItem item;
        item.kind = def::PackKind::sound;
        item.name = std::string("sound/") + effects[id];
        item.binding = effect_binding(id);
        item.original_number = static_cast<int>(id);
        item.where = "SAMPLE.SQZ";
        item.sound.rate = (kAudioSampleRateNumerator + kAudioSampleRateDenominator / 2) / kAudioSampleRateDenominator;
        for (auto sample : assets.sample_bank.subspan(offset, length))
            item.sound.pcm.push_back(static_cast<i16>(static_cast<i8>(sample) * 256));
        offset += length;
        catalog.add(std::move(item));
    }
    const auto bank = std::make_shared<const std::vector<u8>>(assets.sample_bank.begin(), assets.sample_bank.end());
    for (unsigned slot = 0; slot < names.size(); ++slot) {
        const auto module = assets.songs[slot].decoded;
        if (!names[slot] || module.empty()) continue;
        def::PackItem item;
        item.kind = def::PackKind::music;
        item.binding = audio::music_binding(slot);
        item.name = std::string("music/") + names[slot];
        item.original_number = int(slot);
        item.where = audio::kSongFiles[slot];
        item.sound.rate = rate;
        item.sound.channels = 2;
        item.capture_music = [bank, bytes = std::vector<u8>(module.begin(), module.end()), slot] {
            return capture(*bank, bytes, slot);
        };
        catalog.add(std::move(item));
    }
}

}
