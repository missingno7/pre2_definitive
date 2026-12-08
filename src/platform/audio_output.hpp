// Audio output: a push-model sink over the system's audio device.
//
// The device never drives game time. The game produces audio on logical time, converts it to
// the device rate reported here, and pushes it; it reads queued_ns() to keep the amount of
// audio waiting (the latency) bounded. If the queue runs dry the device plays silence.
//
// No SDL types appear here. Obtain the object from Platform::audio().
#pragma once

#include <cstddef>
#include <memory>
#include <span>

#include "core/int.hpp"

namespace pre2::platform {

class AudioOutput {
public:
    // Opens the default playback device (needs SDL's audio subsystem, started by Platform).
    // When no device can be opened the object is still valid: available() is false and every
    // call is accepted and ignored.
    AudioOutput();
    ~AudioOutput();
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    bool available() const;
    int sample_rate() const;   // the device's rate in Hz: produce audio at this rate
    int channels() const;      // interleaved channels per frame (2)

    // Appends interleaved frames (size must be a multiple of channels()). Samples are
    // nominal -1..1 (float) or full-range s16. Output starts on the first call.
    void queue(std::span<const float> interleaved);
    void queue(std::span<const i16> interleaved);

    std::size_t queued_frames() const;   // waiting in the stream (not the device's own buffer)
    i64 queued_ns() const;               // the same, as time at sample_rate()
    void clear();                        // drops everything waiting
    void pause(bool paused);             // device paused (silence); queued audio is kept
    void set_gain(float gain);           // 0..1 master volume (0 mutes)

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace pre2::platform
