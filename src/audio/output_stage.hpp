// The output stage: the one deliberately non-faithful part of the audio path.
//
// Takes the faithful stream (unsigned 8-bit mono, 1e6/119 = 8403.36 Hz, blocks of 168 samples
// from Engine::mix_block) and converts it to a device format: float32 or signed 16-bit mono at
// an arbitrary rate, with a drift-free streaming resampler (windowed-sinc polyphase, the rate
// ratio kept as an exact rational), a volume control, an optional low-pass and a DC blocker
// (the original's silence is 00h, the DAC's negative extreme). Pure computation: no SDL, no
// clock, no allocation per sample. The faithful PCM is never altered by this stage's existence;
// it only reads copies the caller pushes.
//
// Use: push_block() for every block as it is produced, pop_*() whenever the device wants
// frames. Output lags the input by the resampler's latency (latency_frames()).
#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "core/int.hpp"

namespace pre2::audio {

struct OutputConfig {
    u32 out_rate_hz = 48000;    // device rate, 1000..768000
    float volume = 1.0f;        // linear gain, clamped to 0..4
    float lowpass_hz = 0.0f;    // 0 = off; else a 2nd-order Butterworth low-pass at this cutoff
    float dc_block_hz = 5.0f;   // 0 = off; high-pass cutoff removing the 00h-silence offset
};

class OutputStage {
public:
    explicit OutputStage(const OutputConfig& config = {});

    const OutputConfig& config() const { return config_; }
    void set_volume(float linear_gain);      // takes effect on the next frames popped, ramped
    void set_lowpass(float cutoff_hz);       // 0 = off
    void reset();                            // drop all queued audio and filter state
    // Rate trim for clock-drift compensation (presentation only): the resampler's step becomes
    // (1 + ppm / 10^6) times the nominal one, kept as an exact rational. Positive ppm produces
    // fewer output frames per input sample (the queue drains), negative more. Clamped to
    // +-kMaxTrimPpm; takes effect on the next frame produced. 0 restores the exact ratio.
    static constexpr int kMaxTrimPpm = 5000;
    void set_rate_trim_ppm(int ppm);
    int rate_trim_ppm() const { return trim_ppm_; }

    // Appends faithful samples (any count; a block is 168).
    void push_block(std::span<const u8> pcm);
    // For an inaudible mixer, keep the last output frame for the next
    // junction. If the block exceeds max_frames or requires filtering,
    // produce it normally. Returns the number of frames skipped.
    std::size_t push_inaudible(std::span<const u8> pcm, std::size_t max_frames);

    // Frames ready to pop.
    std::size_t available() const { return out_.size() - out_head_; }
    // Pops up to dst.size() frames (volume applied); returns the count written.
    std::size_t pop_f32(std::span<float> dst);
    std::size_t pop_s16(std::span<i16> dst);   // rounded, saturated

    // Output frames of delay between an input sample and its place in the output.
    std::size_t latency_frames() const;
    // Number of output frames that n input samples produce, in the long run (n * rate / 8403.36).
    static double frames_for_input(std::size_t input_samples, u32 out_rate_hz);

private:
    void append(std::span<const u8> pcm);
    void produce();
    void rebuild_lowpass();
    float next_gain_sample();

    OutputConfig config_;
    // input side (post DC blocker), resampler position as an exact rational
    std::vector<float> in_;
    std::size_t ip_ = 0;           // index in in_ of the next output's base sample
    u64 rem_ = 0;                  // fractional position numerator, denominator 119 * out_rate
    u64 den_ = 0;
    u64 step_int_ = 0;             // whole input samples per output frame
    u64 step_rem_ = 0;
    int trim_ppm_ = 0;
    float dc_xp_ = -1.0f, dc_yp_ = 0.0f, dc_r_ = 1.0f;
    // kernel
    std::size_t taps_ = 0, half_ = 0, phases_ = 0;
    std::vector<float> kernel_;    // (phases_ + 1) rows of taps_, rows normalised to sum 1
    // output side
    std::vector<float> out_;
    std::size_t out_head_ = 0;
    float b0_ = 1, b1_ = 0, b2_ = 0, a1_ = 0, a2_ = 0, z1_ = 0, z2_ = 0;
    float gain_ = 1.0f, gain_target_ = 1.0f;
};

}  // namespace pre2::audio
