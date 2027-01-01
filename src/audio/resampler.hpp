#pragma once

#include <definitive/sound_dsp.hpp>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace pre2::audio {

// Streaming mono windowed sinc. Use one instance per lane with identical
// configuration and push sizes. Push before popping; the kernel needs lookahead.
class Resampler {
public:
    static constexpr int max_trim_ppm = 5000;
    explicit Resampler(std::uint32_t output_rate);
    void set_rate_trim_ppm(int ppm);
    void reset();
    void push(std::span<const float> pcm);
    // Advance the kernel phase without computing up to
    // budget discarded frames. Always produce the last valid frame for a junction.
    std::size_t push_inaudible(std::span<const float> pcm, std::size_t budget);
    std::size_t available() const { return output_.size() - read_; }
    std::size_t pop(std::span<float> pcm);
    std::size_t latency_frames() const;

private:
    void append(std::span<const float> pcm);
    void produce();

    std::uint32_t output_rate_;
    std::uint64_t numerator_;
    std::uint64_t denominator_, step_, index_ = 0, remainder_ = 0;
    std::uint64_t whole_ = 0, fraction_ = 0;
    std::size_t half_, read_ = 0;
    def::DcBlocker dc_;
    float dc_decay_ = 1;
    std::vector<float> input_, output_, kernel_;
};

} // namespace pre2::audio
