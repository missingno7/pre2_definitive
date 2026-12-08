#include "shell/test_content.hpp"

#include <cmath>
#include <cstdio>

namespace pre2::shell {

void LinearResampler::process(const std::vector<float>& in, std::vector<float>& out) {
    buf_.insert(buf_.end(), in.begin(), in.end());
    while (pos_ + 1.0 < static_cast<double>(buf_.size())) {
        const auto i = static_cast<std::size_t>(pos_);
        const auto f = static_cast<float>(pos_ - static_cast<double>(i));
        out.push_back(buf_[i] * (1.0f - f) + buf_[i + 1] * f);
        pos_ += step_;
    }
    const auto drop = static_cast<std::size_t>(pos_);
    if (drop > 0) {
        buf_.erase(buf_.begin(), buf_.begin() + static_cast<std::ptrdiff_t>(drop));
        pos_ -= static_cast<double>(drop);
    }
}

TestContent::TestContent() : pixels_(static_cast<std::size_t>(kWidth) * kHeight) {
    period_ = {};
    for (int i = 0; i < kTimerTicksPerFrame; ++i) period_ = period_ + kTimerTick;   // 24.2754 Hz
    draw();
}

void TestContent::on_key(const KeyEvent& e, bool print) {
    const unsigned idx = key_index(e.key);
    if (idx >= kKeyCount) return;
    const u32 bit = 1u << (idx % 32);
    if (e.down) held_[idx / 32] |= bit;
    else held_[idx / 32] &= ~bit;
    ++keys_seen_;
    if (print) std::printf("key 0x%02X %s\n", idx, e.down ? "down" : "up");
}

void TestContent::advance(LogicalDuration dt) {
    pending_ = pending_ + dt;
    bool stepped = false;
    while (pending_ >= period_) {
        pending_ = pending_ - period_;
        step();
        stepped = true;
    }
    if (stepped) draw();
}

void TestContent::step() {
    ++frames_;
    block_x_ += block_dx_;
    if (block_x_ < 0 || block_x_ > kWidth - 24) {
        block_dx_ = -block_dx_;
        block_x_ += 2 * block_dx_;
    }
    block_y_ = 60 + (frames_ % 48 < 24 ? static_cast<int>(frames_ % 24) : 24 - static_cast<int>(frames_ % 24));
}

void TestContent::draw() {
    static const u32 bars[8] = {0xFFFFFF, 0xFFFF00, 0x00FFFF, 0x00FF00, 0xFF00FF, 0xFF0000, 0x0000FF, 0x000000};
    for (int y = 0; y < kHeight; ++y) {
        for (int x = 0; x < kWidth; ++x) {
            u32 c;
            if (y < 130) {
                c = bars[x * 8 / kWidth];
            } else if (y < 150) {
                const u32 g = static_cast<u32>(x * 255 / (kWidth - 1));
                c = (g << 16) | (g << 8) | g;
            } else {
                c = 0x202020;
            }
            pixels_[static_cast<std::size_t>(y) * kWidth + static_cast<std::size_t>(x)] = c;
        }
    }
    // Border: shows the exact edges of the frame (letterboxing and scaling).
    for (int x = 0; x < kWidth; ++x) {
        pixels_[static_cast<std::size_t>(x)] = 0xFFFFFF;
        pixels_[static_cast<std::size_t>(kHeight - 1) * kWidth + static_cast<std::size_t>(x)] = 0xFFFFFF;
    }
    for (int y = 0; y < kHeight; ++y) {
        pixels_[static_cast<std::size_t>(y) * kWidth] = 0xFFFFFF;
        pixels_[static_cast<std::size_t>(y) * kWidth + kWidth - 1] = 0xFFFFFF;
    }
    // The moving block: a 24x24 square, one step per gameplay frame.
    for (int y = 0; y < 24; ++y) {
        for (int x = 0; x < 24; ++x) {
            const bool edge = x == 0 || y == 0 || x == 23 || y == 23;
            pixels_[static_cast<std::size_t>(block_y_ + y) * kWidth + static_cast<std::size_t>(block_x_ + x)] =
                edge ? 0x000000 : 0xFF8000;
        }
    }
    // A key strip at the bottom: one cell per identity 0x00..0x7F, lit while down.
    for (unsigned k = 0; k < kKeyCount; ++k) {
        const bool down = (held_[k / 32] >> (k % 32)) & 1u;
        const u32 c = down ? 0x00FF40 : 0x404040;
        for (int y = 170; y < 190; ++y) {
            for (int x = 0; x < 2; ++x) {
                pixels_[static_cast<std::size_t>(y) * kWidth + 32 + k * 2 + static_cast<std::size_t>(x)] = c;
            }
        }
    }
}

platform::VideoFrame TestContent::frame() const {
    // The held-key strip only changes the picture on the next gameplay frame: input is read at
    // logical-frame granularity, like the game.
    return {kWidth, kHeight, std::span<const u32>(pixels_), platform::kPixelAspect320x200On4x3};
}

void TestContent::fill_audio(platform::AudioOutput& out) {
    if (!out.available()) return;
    if (out.sample_rate() != resampler_rate_) {
        resampler_ = LinearResampler(1'000'000.0 / 119.0, static_cast<double>(out.sample_rate()));
        resampler_rate_ = out.sample_rate();
    }
    constexpr i64 kTargetQueuedNs = 80'000'000;   // keep about 80 ms waiting, never more
    std::vector<float> mono_src, mono_out;
    std::vector<float> stereo;
    for (int guard = 0; guard < 16 && out.queued_ns() < kTargetQueuedNs; ++guard) {
        // One 168-sample block of 8-bit unsigned PCM at 8403.36 Hz, as the audio engine makes.
        mono_src.clear();
        const double w = 2.0 * 3.14159265358979323846 * 440.0 / (1'000'000.0 / 119.0);
        for (int i = 0; i < kAudioBlockSamples; ++i) {
            const auto u = static_cast<u8>(std::lround(128.0 + 90.0 * std::sin(tone_phase_)));
            tone_phase_ += w;
            if (tone_phase_ > 6.283185307179586) tone_phase_ -= 6.283185307179586;
            mono_src.push_back((static_cast<float>(u) - 128.0f) / 128.0f * 0.25f);
        }
        ++blocks_;
        mono_out.clear();
        resampler_.process(mono_src, mono_out);
        stereo.clear();
        for (float s : mono_out) {
            stereo.push_back(s);
            stereo.push_back(s);
        }
        out.queue(std::span<const float>(stereo));
    }
}

}  // namespace pre2::shell
