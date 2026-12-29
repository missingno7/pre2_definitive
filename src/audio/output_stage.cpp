#include "audio/output_stage.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace pre2::audio {

namespace {

constexpr u64 kInputRateNum = 1'000'000;   // input rate = 1e6 / 119 Hz
constexpr u64 kInputRateDen = 119;
constexpr std::size_t kHalfTaps = 16;      // taps per side
constexpr std::size_t kPhases = 512;

double bessel_i0(double x) {
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 40; ++k) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
    }
    return sum;
}

double sinc(double x) {
    if (x == 0.0) return 1.0;
    const double px = std::numbers::pi * x;
    return std::sin(px) / px;
}

}  // namespace

OutputStage::OutputStage(const OutputConfig& config) : config_(config) {
    config_.out_rate_hz = std::clamp<u32>(config_.out_rate_hz, 1000, 768000);
    config_.volume = std::clamp(config_.volume, 0.0f, 4.0f);

    // Taps per side, in input samples; more when downsampling so the transition band stays
    // narrow relative to the output Nyquist.
    const double ratio = (static_cast<double>(kInputRateNum) / static_cast<double>(kInputRateDen)) / config_.out_rate_hz;
    half_ = std::min<std::size_t>(256, static_cast<std::size_t>(std::ceil(static_cast<double>(kHalfTaps) * std::max(1.0, ratio))));
    taps_ = 2 * half_;
    phases_ = kPhases;
    den_ = kInputRateDen * config_.out_rate_hz;
    step_int_ = kInputRateNum / den_;
    step_rem_ = kInputRateNum % den_;

    // Cutoff: the input Nyquist when upsampling, the output Nyquist when downsampling, with
    // a little margin for the transition band.
    const double in_rate = static_cast<double>(kInputRateNum) / static_cast<double>(kInputRateDen);
    const double cutoff = std::min(1.0, config_.out_rate_hz / in_rate) * 0.96;
    const double beta = 8.0;
    const double i0b = bessel_i0(beta);
    kernel_.assign((phases_ + 1) * taps_, 0.0f);
    for (std::size_t p = 0; p <= phases_; ++p) {
        const double frac = static_cast<double>(p) / static_cast<double>(phases_);
        double sum = 0.0;
        std::vector<double> row(taps_);
        for (std::size_t t = 0; t < taps_; ++t) {
            // tap t addresses input sample ip - half + 1 + t; its distance from the output point
            const double d = static_cast<double>(t) - static_cast<double>(half_ - 1) - frac;
            const double w = d / static_cast<double>(half_);
            const double win = std::abs(w) >= 1.0 ? 0.0 : bessel_i0(beta * std::sqrt(1.0 - w * w)) / i0b;
            row[t] = cutoff * sinc(cutoff * d) * win;
            sum += row[t];
        }
        for (std::size_t t = 0; t < taps_; ++t) kernel_[p * taps_ + t] = static_cast<float>(row[t] / sum);
    }
    reset();
    set_volume(config_.volume);
    gain_ = gain_target_;
    set_lowpass(config_.lowpass_hz);
}

void OutputStage::reset() {
    in_.assign(half_ - 1, 0.0f);   // history before the first sample: silence
    ip_ = half_ - 1;
    rem_ = 0;
    out_.clear();
    out_head_ = 0;
    dc_xp_ = -1.0f;                // the original's silence
    dc_yp_ = 0.0f;
    z1_ = z2_ = 0.0f;
    if (config_.dc_block_hz > 0.0f) {
        const double in_rate = static_cast<double>(kInputRateNum) / static_cast<double>(kInputRateDen);
        dc_r_ = static_cast<float>(std::exp(-2.0 * std::numbers::pi * config_.dc_block_hz / in_rate));
    } else {
        dc_r_ = 1.0f;
    }
}

void OutputStage::set_rate_trim_ppm(int ppm) {
    // The position unit is 1/den_ input sample and the nominal step is kInputRateNum = 10^6 of
    // them, so one unit of step is exactly one ppm.
    trim_ppm_ = std::clamp(ppm, -kMaxTrimPpm, kMaxTrimPpm);
    const u64 step = static_cast<u64>(static_cast<i64>(kInputRateNum) + trim_ppm_);
    step_int_ = step / den_;
    step_rem_ = step % den_;
}

void OutputStage::set_volume(float linear_gain) {
    config_.volume = std::clamp(linear_gain, 0.0f, 4.0f);
    gain_target_ = config_.volume;
}

void OutputStage::set_lowpass(float cutoff_hz) {
    config_.lowpass_hz = cutoff_hz;
    rebuild_lowpass();
}

void OutputStage::rebuild_lowpass() {
    const double fs = config_.out_rate_hz;
    if (config_.lowpass_hz <= 0.0f || config_.lowpass_hz >= 0.49 * fs) {
        b0_ = 1; b1_ = b2_ = a1_ = a2_ = 0;
        return;
    }
    // RBJ biquad, Butterworth Q.
    const double w0 = 2.0 * std::numbers::pi * config_.lowpass_hz / fs;
    const double alpha = std::sin(w0) / std::numbers::sqrt2;
    const double cw = std::cos(w0);
    const double a0 = 1.0 + alpha;
    b0_ = static_cast<float>((1.0 - cw) / 2.0 / a0);
    b1_ = static_cast<float>((1.0 - cw) / a0);
    b2_ = b0_;
    a1_ = static_cast<float>(-2.0 * cw / a0);
    a2_ = static_cast<float>((1.0 - alpha) / a0);
}

void OutputStage::push_block(std::span<const u8> pcm) {
    append(pcm);
    produce();
}

std::size_t OutputStage::push_inaudible(std::span<const u8> pcm, std::size_t max_frames) {
    append(pcm);
    std::size_t skipped = 0;
    if (ip_ + half_ < in_.size() && config_.lowpass_hz == 0 && z1_ == 0 && z2_ == 0 && gain_ == gain_target_) {
        // The last valid position is strictly below (size - half) * den.
        // Advance the same rational phase as produce(), without doing any
        // windowed-sinc sums for the discarded samples.
        const u64 step = step_int_ * den_ + step_rem_;
        const u64 distance = (in_.size() - half_ - ip_) * den_ - rem_;
        const u64 n = (distance - 1) / step;
        if (n < max_frames) {
            const u64 position = rem_ + n * step;
            ip_ += static_cast<std::size_t>(position / den_);
            rem_ = position % den_;
            skipped = static_cast<std::size_t>(n);
        }
    }
    produce();
    return skipped;
}

void OutputStage::append(std::span<const u8> pcm) {
    in_.reserve(in_.size() + pcm.size());
    for (u8 v : pcm) {
        float x = (static_cast<float>(v) - 128.0f) * (1.0f / 128.0f);
        if (config_.dc_block_hz > 0.0f) {
            const float y = x - dc_xp_ + dc_r_ * dc_yp_;
            dc_xp_ = x;
            dc_yp_ = y;
            x = y;
        }
        in_.push_back(x);
    }
}

void OutputStage::produce() {
    // An output frame needs input samples up to ip_ + half_.
    while (ip_ + half_ < in_.size()) {
        const double frac = static_cast<double>(rem_) / static_cast<double>(den_);
        const double fp = frac * static_cast<double>(phases_);
        std::size_t p0 = static_cast<std::size_t>(fp);
        if (p0 >= phases_) p0 = phases_ - 1;
        const float mix = static_cast<float>(fp - static_cast<double>(p0));
        const float* k0 = &kernel_[p0 * taps_];
        const float* k1 = k0 + taps_;
        const float* x = &in_[ip_ + 1 - half_];
        float acc = 0.0f;
        for (std::size_t t = 0; t < taps_; ++t) acc += x[t] * (k0[t] + mix * (k1[t] - k0[t]));

        // optional low-pass (transposed direct form II)
        const float y = b0_ * acc + z1_;
        z1_ = b1_ * acc - a1_ * y + z2_;
        z2_ = b2_ * acc - a2_ * y;
        out_.push_back(y);

        ip_ += step_int_;
        rem_ += step_rem_;
        if (rem_ >= den_) { rem_ -= den_; ++ip_; }
    }
    // Drop consumed history, keeping what the next frame's taps need.
    if (ip_ > half_ + 4096) {
        const std::size_t drop = ip_ - (half_ - 1);
        in_.erase(in_.begin(), in_.begin() + static_cast<std::ptrdiff_t>(drop));
        ip_ -= drop;
    }
}

float OutputStage::next_gain_sample() {
    if (gain_ != gain_target_) {
        const float step = 1.0f / 256.0f * (gain_target_ > gain_ ? 1.0f : -1.0f);
        gain_ += step;
        if ((step > 0 && gain_ > gain_target_) || (step < 0 && gain_ < gain_target_)) gain_ = gain_target_;
    }
    return gain_;
}

std::size_t OutputStage::pop_f32(std::span<float> dst) {
    const std::size_t n = std::min(dst.size(), available());
    for (std::size_t i = 0; i < n; ++i) dst[i] = out_[out_head_ + i] * next_gain_sample();
    out_head_ += n;
    if (out_head_ > 8192 && out_head_ * 2 > out_.size()) {
        out_.erase(out_.begin(), out_.begin() + static_cast<std::ptrdiff_t>(out_head_));
        out_head_ = 0;
    }
    return n;
}

std::size_t OutputStage::pop_s16(std::span<i16> dst) {
    const std::size_t n = std::min(dst.size(), available());
    for (std::size_t i = 0; i < n; ++i) {
        const float v = out_[out_head_ + i] * next_gain_sample() * 32768.0f;
        dst[i] = static_cast<i16>(std::clamp(std::lround(v), -32768L, 32767L));
    }
    out_head_ += n;
    if (out_head_ > 8192 && out_head_ * 2 > out_.size()) {
        out_.erase(out_.begin(), out_.begin() + static_cast<std::ptrdiff_t>(out_head_));
        out_head_ = 0;
    }
    return n;
}

std::size_t OutputStage::latency_frames() const {
    const double in_rate = static_cast<double>(kInputRateNum) / static_cast<double>(kInputRateDen);
    return static_cast<std::size_t>(std::ceil(static_cast<double>(half_) * config_.out_rate_hz / in_rate));
}

double OutputStage::frames_for_input(std::size_t input_samples, u32 out_rate_hz) {
    return static_cast<double>(input_samples) * static_cast<double>(out_rate_hz) * static_cast<double>(kInputRateDen) /
           static_cast<double>(kInputRateNum);
}

}  // namespace pre2::audio
