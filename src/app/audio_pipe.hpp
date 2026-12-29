// AudioPipe: the faithful PCM blocks of the game -> device frames, with the queue kept near a
// target latency. Presentation only: nothing here reaches the game or its clock.
//
// Timeline. Blocks carry logical start times. They are laid on a sample timeline (one sample
// = kAudioSample) and the timeline is released to the output stage up to `now - delay`, so:
//  - a gap in the block chain (output stopped, F3 off, a song change) comes out as silence
//    (00h, the original's silence) of exactly its length;
//  - a block that starts before the previous one ended (OutputStart restarts the chain)
//    truncates the previous one at its start, as a restarted transfer does;
//  - before the first block, the stream is silence on logical time.
// `delay` is one block period: every block that can still overlap the released part has
// started by then. A block start is placed on the nearest sample (error <= half a sample, not
// accumulated: the cursor is exact logical time).
//
// Queue control. The logical clock is the master; the device clock and the wall clock (which
// drives logical time) drift apart by a few tens of ppm. The control keeps the device queue
// near `target` without touching game timing and without clicks:
//  - drift: a bounded resampling-ratio trim of the output stage (+-kMaxTrimPpm, i.e. at most
//    1.7 cents of pitch), proportional to the smoothed queue error;
//  - start and underrun (the device ran dry: a discontinuity has already happened): silence is
//    inserted up to the target;
//  - otherwise silence is only inserted or dropped where the signal is silent (both sides of
//    the junction below kSilence), when the queue is far off target (a stall, a debugger);
//  - a queue beyond one second is dropped (counted as a clear).
#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "audio/output_stage.hpp"
#include "core/int.hpp"
#include "core/logical_time.hpp"

namespace pre2::app {

struct AudioPipeConfig {
    u32 device_rate = 48000;
    int channels = 2;             // interleaved output channels (the mono signal duplicated)
    double target_ms = 60.0;      // device queue target
    float volume = 1.0f;
};

struct AudioPipeStats {
    u64 blocks = 0;               // faithful blocks received
    u64 overlaps = 0;             // blocks that truncated their predecessor
    u64 pumps = 0;
    u64 underruns = 0;            // pumps that found the device queue empty (after the start)
    u64 frames_out = 0;           // device frames handed out (silence padding included)
    u64 silence_inserted = 0;     // frames of padding (start, underruns, low queue at silence)
    u64 silence_dropped = 0;      // silent frames dropped (high queue)
    u64 clears = 0;               // device queue dropped (beyond one second)
    u64 pumps_measured = 0;       // pumps with output after the start
    std::size_t queue_min = 0;    // device queue before a push, frames (after the start)
    std::size_t queue_max = 0;
    int trim_min = 0, trim_max = 0;   // ppm
    int trim = 0;                 // current
};

class AudioPipe {
public:
    static constexpr int kMaxTrimPpm = 1000;
    static constexpr float kSilence = 1.0f / 1024.0f;

    explicit AudioPipe(const AudioPipeConfig& config);

    // A block of faithful PCM (168 unsigned 8-bit samples) starting at logical time `start`.
    // Blocks arrive in time order.
    void add_block(LogicalTime start, std::span<const u8> pcm);

    // Releases the timeline up to `now - delay` and returns the interleaved frames to queue.
    // `device_queued` is the device queue depth (frames) now. `clear_device` is set when the
    // device queue must be dropped before queueing `out`.
    // With audible=false advance the same clock and queue controller but discard the output.
    void pump(LogicalTime now, std::size_t device_queued, std::vector<float>& out, bool& clear_device, bool audible = true);

    const AudioPipeStats& stats() const { return stats_; }
    u32 device_rate() const { return config_.device_rate; }
    std::size_t target_frames() const { return target_; }

private:
    std::size_t release(LogicalTime until, std::size_t skip_budget);

    AudioPipeConfig config_;
    audio::OutputStage stage_;
    std::size_t target_ = 0;

    LogicalTime cursor_{};          // logical time of tl_[0]
    std::vector<u8> tl_;            // samples from cursor_ on (shorter: silence follows)
    std::vector<u8> released_;      // scratch
    std::vector<float> mono_;       // scratch

    bool started_ = false;
    bool have_last_ = false;
    float last_ = 0.0f;             // last frame handed out
    double ema_ = 0.0;              // smoothed queue depth after a push, frames
    AudioPipeStats stats_;
};

}  // namespace pre2::app
