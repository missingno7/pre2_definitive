// EnhancedPipe: the game's audio events -> device frames through the enhanced engine, with the
// queue kept near a target latency. The enhanced counterpart of AudioPipe (same queue control);
// presentation only: nothing here reaches the game or its clock.
//
// Timeline. The engine renders logical time. Each pump() renders from where the engine is up to
// the game's `now`: every event up to `now` has been submitted by then (the game has run to
// `now`), so no delay is needed and the audio has no latency beyond the device queue. The frame
// count follows the logical time exactly, scaled by the rate trim (below); the frames the
// engine produces cover that time, so the tracker ticks and the effects land where logical time
// puts them.
//
// Queue control (the same law as AudioPipe, see there):
//  - drift: a bounded trim of the frames produced per logical second (+-kMaxTrimPpm, at most
//    1.7 cents of pitch), proportional to the smoothed queue error. Positive ppm: fewer frames
//    per second of logical time (the queue drains);
//  - start and underrun: silence is inserted up to the target;
//  - otherwise silence is only inserted or dropped where the signal is silent, when the queue
//    is far off target (a stall, a debugger);
//  - a queue beyond one second is dropped (counted as a clear).
// A pause of the game (logical time stands still) renders nothing; time then resumes where it
// was, with no burst.
#pragma once
#include <definitive/audio_queue.hpp>

#include <cstddef>
#include <vector>

#include "app/audio_pipe.hpp"
#include "audio/enhanced_engine.hpp"
#include "core/logical_time.hpp"
#include "runtime/game.hpp"

namespace pre2::app {

struct EnhancedPipeConfig {
    u32 device_rate = 48000;
    int channels = 2;             // interleaved output channels (a mono device gets the downmix; beyond two, silence)
    double target_ms = 60.0;      // device queue target
    float music_gain = 1.0f;      // 0..1
    float effects_gain = 1.0f;    // 0..1
    bool spatial = true;
};

class EnhancedPipe {
public:
    static constexpr int kMaxTrimPpm = def::AudioQueue::max_trim_ppm;
    static constexpr float kSilence = 1.0f / 1024.0f;
    // The most logical time one render call covers (the rest is rendered in further calls).
    static constexpr i64 kChunkMs = 50;

    EnhancedPipe(const audio::EngineAssets& assets, const EnhancedPipeConfig& config);

    // An audio event of the game, in time order.
    void add_event(const AudioEvent& event);

    void set_gains(float music, float effects, bool spatial);

    // Renders up to logical time `now` and returns the interleaved frames to queue.
    // `device_queued` is the device queue depth (frames) now. `clear_device` is set when the
    // device queue must be dropped before queueing `out`.
    void pump(LogicalTime now, std::size_t device_queued, std::vector<float>& out, bool& clear_device);

    // `blocks` counts the events received; `overlaps` is unused.
    const AudioPipeStats& stats() const { return stats_; }
    const audio::EnhancedStats& engine_stats() const { return engine_.stats(); }
    u32 device_rate() const { return config_.device_rate; }
    std::size_t target_frames() const { return queue_.target(); }
    LogicalTime time() const { return engine_.time(); }
    audio::TrackerView tracker_view() const { return engine_.tracker_view(); }

private:
    EnhancedPipeConfig config_;
    audio::EnhancedEngine engine_;
    def::AudioQueue queue_{config_.device_rate, static_cast<std::size_t>(config_.target_ms * 1e-3 * config_.device_rate),
                           config_.device_rate / 50};

    std::vector<float> frames_;     // scratch: the stereo frames rendered by this pump
    std::vector<float> chunk_;
    bool have_last_ = false;
    float last_[2] = {0.0f, 0.0f};  // last frame handed out
    AudioPipeStats stats_;
};

}  // namespace pre2::app
