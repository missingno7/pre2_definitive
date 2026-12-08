// Bring-up content: a generated 320x200 picture (colour bars and a moving block advanced by the
// fixed 24.2754 Hz gameplay clock of core/logical_time.hpp), a 440 Hz tone produced the way the
// real audio engine will (8403.36 Hz u8 blocks) and converted to the device rate by a small
// local resampler, and a key print-out. The real game replaces this class.
#pragma once

#include <vector>

#include "core/int.hpp"
#include "core/keys.hpp"
#include "core/logical_time.hpp"
#include "platform/audio_output.hpp"
#include "platform/video_frame.hpp"

namespace pre2::shell {

// Streaming linear-interpolation resampler, mono float in, mono float out.
class LinearResampler {
public:
    LinearResampler(double source_rate, double target_rate)
        : step_(source_rate / target_rate) {}
    // Appends the resampled `in` to `out`.
    void process(const std::vector<float>& in, std::vector<float>& out);

private:
    double step_;           // source samples per output sample
    double pos_ = 0.0;      // position in buf_ of the next output sample
    std::vector<float> buf_;
};

class TestContent {
public:
    static constexpr int kWidth = 320;
    static constexpr int kHeight = 200;

    TestContent();

    void on_key(const KeyEvent& e, bool print);
    void advance(LogicalDuration dt);      // gameplay frames elapse on logical time
    platform::VideoFrame frame() const;
    void fill_audio(platform::AudioOutput& out);

    unsigned logical_frames() const { return frames_; }
    LogicalDuration period() const { return period_; }
    // Test inspection.
    unsigned keys_seen() const { return keys_seen_; }
    unsigned audio_blocks() const { return blocks_; }

private:
    void draw();
    void step();

    std::vector<u32> pixels_;
    LogicalDuration period_;   // one gameplay frame: WaitSoundTicks timer ticks
    LogicalDuration pending_;  // logical time not yet consumed by whole frames
    unsigned frames_ = 0;
    int block_x_ = 0, block_dx_ = 3, block_y_ = 0;
    u32 held_[kKeyCount / 32] = {};   // keys currently down (the identity space of core/keys.hpp)
    unsigned keys_seen_ = 0;
    unsigned blocks_ = 0;
    double tone_phase_ = 0.0;
    LinearResampler resampler_{1'000'000.0 / 119.0, 48000.0};
    int resampler_rate_ = 48000;
};

}  // namespace pre2::shell
