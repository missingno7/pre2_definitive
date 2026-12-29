#include "platform/audio_output.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <vector>

namespace pre2::platform {

struct AudioOutput::Impl {
    SDL_AudioStream* stream = nullptr;
    int rate = 0;
    int channels = 2;
    std::vector<float> scratch;   // s16 -> float conversion
};

AudioOutput::AudioOutput() : impl_(std::make_unique<Impl>()) {
    if (SDL_WasInit(SDL_INIT_AUDIO) == 0) return;
    int rate = 0;
#if defined(__ANDROID__)
    // GameActivity supplies AudioManager's output rate. Before the device
    // opens SDL can report 44100 even on a 48000 Hz fast mixer.
    if (const char* hz = SDL_GetHint(SDL_HINT_AUDIO_FREQUENCY)) {
        const int preferred = SDL_atoi(hz);
        if (preferred >= 8000 && preferred <= 192000) rate = preferred;
    }
#endif
    if (!rate) {
        SDL_AudioSpec device{};
        if (SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &device, nullptr) && device.freq > 0) {
            rate = device.freq;
        } else {
            SDL_ClearError();
            rate = 48000;
        }
    }
    SDL_AudioSpec want{};
    want.format = SDL_AUDIO_F32;
    want.channels = impl_->channels;
    want.freq = rate;
    impl_->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &want, nullptr, nullptr);
    if (impl_->stream == nullptr) {
        SDL_Log("audio: cannot open the playback device: %s", SDL_GetError());
        return;
    }
    impl_->rate = rate;
    // SDL opens the device paused. No callback: the caller pushes, the device plays silence
    // whenever the queue is empty.
    SDL_ResumeAudioStreamDevice(impl_->stream);
}

AudioOutput::~AudioOutput() {
    if (impl_ && impl_->stream != nullptr) {
        SDL_DestroyAudioStream(impl_->stream);   // closes the device it opened
    }
}

bool AudioOutput::available() const { return impl_->stream != nullptr; }
int AudioOutput::sample_rate() const { return impl_->rate; }
int AudioOutput::channels() const { return impl_->channels; }

void AudioOutput::queue(std::span<const float> interleaved) {
    if (impl_->stream == nullptr || interleaved.empty()) return;
    const std::size_t whole = interleaved.size() / static_cast<std::size_t>(impl_->channels) *
                              static_cast<std::size_t>(impl_->channels);
    if (!SDL_PutAudioStreamData(impl_->stream, interleaved.data(),
                                static_cast<int>(whole * sizeof(float)))) {
        SDL_Log("audio: queue failed: %s", SDL_GetError());
    }
}

void AudioOutput::queue(std::span<const i16> interleaved) {
    if (impl_->stream == nullptr || interleaved.empty()) return;
    impl_->scratch.resize(interleaved.size());
    for (std::size_t i = 0; i < interleaved.size(); ++i) {
        impl_->scratch[i] = static_cast<float>(interleaved[i]) * (1.0f / 32768.0f);
    }
    queue(std::span<const float>(impl_->scratch));
}

std::size_t AudioOutput::queued_frames() const {
    if (impl_->stream == nullptr) return 0;
    const int bytes = SDL_GetAudioStreamQueued(impl_->stream);
    if (bytes <= 0) return 0;
    return static_cast<std::size_t>(bytes) / (sizeof(float) * static_cast<std::size_t>(impl_->channels));
}

i64 AudioOutput::queued_ns() const {
    if (impl_->rate <= 0) return 0;
    return static_cast<i64>(queued_frames()) * 1'000'000'000LL / impl_->rate;
}

void AudioOutput::clear() {
    if (impl_->stream != nullptr) SDL_ClearAudioStream(impl_->stream);
}

void AudioOutput::pause(bool paused) {
    if (impl_->stream == nullptr) return;
    if (paused) {
        SDL_PauseAudioStreamDevice(impl_->stream);
    } else {
        SDL_ResumeAudioStreamDevice(impl_->stream);
    }
}

void AudioOutput::set_gain(float gain) {
    if (impl_->stream != nullptr) SDL_SetAudioStreamGain(impl_->stream, std::clamp(gain, 0.0f, 1.0f));
}

}  // namespace pre2::platform
