// Adapted from the MIT output stage in Prehistorik 2 Definitive.
#include "audio/resampler.hpp"
#include "core/logical_time.hpp"
#include <definitive/detail/sinc_kernel.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace pre2::audio {
namespace {

constexpr std::size_t phases = 512;
constexpr std::uint64_t million = 1'000'000;

} // namespace

Resampler::Resampler(std::uint32_t output_rate) : output_rate_(output_rate) {
    if (!output_rate) throw std::invalid_argument("invalid resampler output rate");
    const auto base = std::uint64_t(kAudioSampleRateDenominator) * output_rate;
    const auto common = std::gcd(std::uint64_t(kAudioSampleRateNumerator), base);
    denominator_ = base / common * million;
    numerator_ = kAudioSampleRateNumerator / common;
    set_rate_trim_ppm(0);

    const double in_rate = double(kAudioSampleRateNumerator) / kAudioSampleRateDenominator;
    const double ratio = in_rate / output_rate;
    half_ = static_cast<std::size_t>(std::min(256., std::ceil(16 * std::max(1., ratio))));
    kernel_ = def::detail::make_sinc_kernel(half_, phases, std::min(1., output_rate / in_rate) * .96);
    dc_decay_ = float(std::exp(-2 * std::numbers::pi * 5.f / in_rate));
    reset();
}

void Resampler::set_rate_trim_ppm(int ppm) {
    step_ = numerator_ * (1'000'000 + std::clamp(ppm, -max_trim_ppm, max_trim_ppm));
    whole_ = step_ / denominator_;
    fraction_ = step_ % denominator_;
}

void Resampler::reset() {
    input_.assign(half_ - 1, 0.f);
    index_ = half_ - 1;
    remainder_ = 0;
    output_.clear();
    read_ = 0;
    dc_.reset(-1);
}

void Resampler::append(std::span<const float> pcm) {
    for (float sample : pcm)
        input_.push_back(dc_.process(sample, dc_decay_));
}

void Resampler::push(std::span<const float> pcm) {
    append(pcm);
    produce();
}

std::size_t Resampler::push_inaudible(std::span<const float> pcm, std::size_t budget) {
    append(pcm);
    std::size_t skipped = 0;
    if (index_ + half_ < input_.size()) {
        const auto count = input_.size() - half_ - index_;
        if (count <= std::numeric_limits<std::uint64_t>::max() / denominator_) {
            const auto distance = count * denominator_ - remainder_;
            const auto discard = (distance - 1) / step_;
            if (discard <= budget) {
                const auto position = remainder_ + discard * step_;
                index_ += position / denominator_;
                remainder_ = position % denominator_;
                skipped = static_cast<std::size_t>(discard);
            }
        }
    }
    produce();
    return skipped;
}

void Resampler::produce() {
    const auto taps = half_ * 2;
    while (index_ + half_ < input_.size()) {
        const double phase = (double(remainder_) / double(denominator_)) * phases;
        const auto row = std::min(phases - 1, std::size_t(phase));
        const float blend = float(phase - double(row));
        const float* k0 = &kernel_[row * taps];
        const float* k1 = k0 + taps;
        const float* x = &input_[index_ + 1 - half_];
        float sample = 0;
        for (std::size_t i = 0; i < taps; ++i)
            sample += x[i] * (k0[i] + blend * (k1[i] - k0[i]));
        output_.push_back(sample);
        index_ += whole_;
        remainder_ += fraction_;
        if (remainder_ >= denominator_) {
            ++index_;
            remainder_ -= denominator_;
        }
    }
    if (index_ > half_ + 4096) {
        const auto drop = std::min<std::uint64_t>(input_.size(), index_ - (half_ - 1));
        input_.erase(input_.begin(), input_.begin() + std::ptrdiff_t(drop));
        index_ -= drop;
    }
}

std::size_t Resampler::pop(std::span<float> pcm) {
    const auto count = std::min(pcm.size(), available());
    std::copy_n(output_.begin() + std::ptrdiff_t(read_), count, pcm.begin());
    read_ += count;
    if (read_ == output_.size()) {
        output_.clear();
        read_ = 0;
    } else if (read_ > 8192 && read_ > output_.size() / 2) {
        output_.erase(output_.begin(), output_.begin() + std::ptrdiff_t(read_));
        read_ = 0;
    }
    return count;
}

std::size_t Resampler::latency_frames() const {
    return static_cast<std::size_t>(std::ceil(double(half_) * output_rate_ *
                                             kAudioSampleRateDenominator / kAudioSampleRateNumerator));
}

} // namespace pre2::audio
