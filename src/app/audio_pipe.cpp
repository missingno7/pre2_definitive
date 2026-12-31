#include "app/audio_pipe.hpp"

#include <algorithm>

namespace pre2::app {

namespace {

constexpr i64 kSampleUnits = kAudioSample.sec * kUnitsPerSecond + kAudioSample.frac;
constexpr i64 kMaxReleaseSamples = 100'000;   // kSampleUnits * this fits in 63 bits

// Whole samples in a non-negative duration (rounded down; `round` to nearest), capped.
i64 samples_in(LogicalDuration d, bool round) {
    if (d.sec < 0) return 0;
    if (d.sec >= 10) return kMaxReleaseSamples;   // 10 s: far beyond any real step
    const i64 units = d.sec * kUnitsPerSecond + d.frac;
    return std::min<i64>((units + (round ? kSampleUnits / 2 : 0)) / kSampleUnits, kMaxReleaseSamples);
}

}  // namespace

AudioPipe::AudioPipe(const AudioPipeConfig& config)
    : config_(config), stage_({kAudioSampleRateNumerator, kAudioSampleRateDenominator,
                              config.device_rate, 0, 5, -1}) {
    config_.channels = std::max(config_.channels, 1);
    config_.volume = std::clamp(config_.volume, 0.f, 4.f);
}

void AudioPipe::add_block(LogicalTime start, std::span<const u8> pcm) {
    ++stats_.blocks;
    i64 at = 0;   // index of the block's first sample on the timeline
    if (start >= cursor_) {
        at = samples_in(start - cursor_, true);
    } else {
        at = -samples_in(cursor_ - start, true);   // already released: its head is lost
    }
    const std::size_t skip = at < 0 ? static_cast<std::size_t>(-at) : 0;
    const std::size_t pos = at < 0 ? 0 : static_cast<std::size_t>(at);
    if (pos < tl_.size()) ++stats_.overlaps;
    tl_.resize(pos, 0x00);   // truncate the predecessor, or fill the gap with silence
    if (skip < pcm.size()) tl_.insert(tl_.end(), pcm.begin() + static_cast<std::ptrdiff_t>(skip), pcm.end());
}

std::size_t AudioPipe::release(LogicalTime until, std::size_t skip_budget) {
    while (until > cursor_) {
        const i64 n = samples_in(until - cursor_, false);
        if (n <= 0) break;
        const auto count = static_cast<std::size_t>(n);
        released_.assign(count, -1.f); // the unsigned DAC's 00h silence
        const std::size_t from_tl = std::min(count, tl_.size());
        std::transform(tl_.begin(), tl_.begin() + static_cast<std::ptrdiff_t>(from_tl), released_.begin(),
                       [](u8 value) { return (static_cast<float>(value) - 128.f) / 128.f; });
        tl_.erase(tl_.begin(), tl_.begin() + static_cast<std::ptrdiff_t>(from_tl));
        cursor_ = cursor_ + LogicalDuration::from_units(kSampleUnits * n);
        // Only skip when this is the whole release, so the queue decision
        // below has all samples available if it needs to remove silence.
        if (skip_budget && until - cursor_ < kAudioSample)
            return stage_.push_inaudible(released_, skip_budget);
        skip_budget = 0;
        stage_.push(released_);
    }
    return 0;
}

void AudioPipe::pump(LogicalTime now, std::size_t device_queued, std::vector<float>& out, bool& clear_device, bool audible) {
    out.clear();
    clear_device = false;
    ++stats_.pumps;
    const auto budget = audible ? 0 : queue_.standby_budget(device_queued);
    const auto skipped = now > kAudioBlock ? release(now - kAudioBlock, budget) : 0;
    mono_.resize(stage_.available());
    mono_.resize(stage_.pop(mono_));
    if (mono_.empty()) return;
    for (auto& sample : mono_) sample *= config_.volume;

    clear_device = queue_.write(device_queued, mono_, 1, config_.channels, kSilence,
                                out, stats_, audible, skipped);
    stage_.set_rate_trim_ppm(stats_.trim);
}

}  // namespace pre2::app
