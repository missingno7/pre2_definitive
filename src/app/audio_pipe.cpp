#include "app/audio_pipe.hpp"

#include <algorithm>
#include <cmath>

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
    : config_(config), stage_(audio::OutputConfig{config.device_rate, config.volume, 0.0f, 5.0f}) {
    config_.channels = std::max(config_.channels, 1);
    target_ = static_cast<std::size_t>(config_.target_ms * 1e-3 * static_cast<double>(config_.device_rate));
    ema_ = static_cast<double>(target_);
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
        released_.assign(count, 0x00);
        const std::size_t from_tl = std::min(count, tl_.size());
        std::copy_n(tl_.begin(), from_tl, released_.begin());
        tl_.erase(tl_.begin(), tl_.begin() + static_cast<std::ptrdiff_t>(from_tl));
        cursor_ = cursor_ + LogicalDuration::from_units(kSampleUnits * n);
        // Only skip when this is the whole release, so the queue decision
        // below has all samples available if it needs to remove silence.
        if (skip_budget && until - cursor_ < kAudioSample)
            return stage_.push_inaudible(released_, skip_budget);
        skip_budget = 0;
        stage_.push_block(released_);
    }
    return 0;
}

void AudioPipe::pump(LogicalTime now, std::size_t device_queued, std::vector<float>& out, bool& clear_device, bool audible) {
    out.clear();
    clear_device = false;
    ++stats_.pumps;
    // Outside the normal queue range the controller inspects individual
    // samples for silent junctions, even when the other mixer is playing.
    const bool can_skip = !audible && started_ && device_queued >= target_ / 2 && device_queued < 2 * target_;
    const auto budget = can_skip ? 2 * target_ - device_queued : 0;
    const auto skipped = now > kAudioBlock ? release(now - kAudioBlock, budget) : 0;
    mono_.resize(stage_.available());
    mono_.resize(stage_.pop_f32(mono_));
    if (mono_.empty()) return;

    std::size_t pad = 0;      // silence frames before the chunk
    std::size_t drop = 0;     // silent frames to drop from the chunk
    std::size_t q = device_queued;
    if (!started_) {
        started_ = true;
        pad = target_;
    } else {
        if (q > config_.device_rate) {
            clear_device = true;
            ++stats_.clears;
        }
        const bool first = stats_.pumps_measured++ == 0;
        stats_.queue_min = first ? q : std::min(stats_.queue_min, q);
        stats_.queue_max = first ? q : std::max(stats_.queue_max, q);
        if (clear_device) q = 0;
        const std::size_t after = q + skipped + mono_.size();
        if (q == 0) {
            if (!clear_device) ++stats_.underruns;
            pad = after < target_ ? target_ - after : 0;
        } else if (after < target_ / 2) {
            const bool silent_junction = (!have_last_ || std::fabs(last_) < kSilence) && std::fabs(mono_[0]) < kSilence;
            if (silent_junction) pad = target_ - after;
        } else if (after > 2 * target_) {
            drop = after - target_;
        }
    }

    const auto channels = static_cast<std::size_t>(config_.channels);
    if (audible) {
        out.reserve((pad + mono_.size()) * channels);
        out.assign(pad * channels, 0.0f);
    }
    stats_.silence_inserted += pad;
    float prev = pad > 0 ? 0.0f : (have_last_ ? last_ : 0.0f);
    std::size_t emitted = pad + skipped;
    for (float x : mono_) {
        if (drop > 0 && std::fabs(x) < kSilence && std::fabs(prev) < kSilence) {
            --drop;
            ++stats_.silence_dropped;
            continue;
        }
        if (audible) {
            for (std::size_t c = 0; c < channels; ++c) out.push_back(x);
        }
        prev = x;
        ++emitted;
    }
    have_last_ = emitted > 0 || have_last_;
    last_ = prev;
    stats_.frames_out += emitted;

    // Drift: proportional trim on the smoothed queue depth after the push (time constant ~2 s).
    const double rate = static_cast<double>(config_.device_rate);
    const double w = std::min(1.0, static_cast<double>(emitted) / (2.0 * rate));
    ema_ += w * (static_cast<double>(q + emitted) - ema_);
    const double err_ms = (ema_ - static_cast<double>(target_)) * 1000.0 / rate;
    const int trim = static_cast<int>(std::lround(std::clamp(err_ms * 20.0, -1.0 * kMaxTrimPpm, 1.0 * kMaxTrimPpm)));
    stage_.set_rate_trim_ppm(trim);
    stats_.trim = trim;
    stats_.trim_min = std::min(stats_.trim_min, trim);
    stats_.trim_max = std::max(stats_.trim_max, trim);
}

}  // namespace pre2::app
