// EnhancedEngine: the enhanced audio mode. The original's music sequencer (Sequencer, exact) with
// a new mixer: float, stereo, at the device rate.
//
// What stays the original's: the song data, the note and tempo sequence (one tracker tick per
// 19992 us from the instant the block chain starts), the pitch of every note (the original's
// step table), the loops, and when sound is on at all (device, readiness, F3, the music path).
// What is new: the music voices play the module's 8-bit samples at full resolution through a
// windowed-sinc interpolator (no 6-bit rescale, no volume table, no 8-bit wrap-around); the four
// channels are placed left, right, right, left with partial separation; sound effects play on a
// small voice pool (they overlap, and the music never loses a channel to them), each with a
// pan; start, stop and volume changes are de-clicked; a soft limiter keeps the sum in range.
//
// The engine has no clock. Commands are submitted with the logical instant they happened at;
// render() produces device frames that cover a given stretch of logical time and applies the
// commands and the tracker ticks at their exact instants within it (to the frame). The result
// is a function of the commands and of the covered durations: splitting the same time into
// other chunks gives the same audio (up to float rounding of the per-chunk frame period).
//
// Audio never influences the game: the engine only reads copies of the commands.
#pragma once

#include <array>
#include <memory>
#include <span>

#include "audio/engine.hpp"
#include "audio/sequencer.hpp"
#include "core/int.hpp"
#include "core/logical_time.hpp"

namespace def { struct PackSound; }

namespace pre2::audio {

// Constants of the mix (see enhanced_engine.cpp for what each does).
inline constexpr int kEffectVoices = 8;            // simultaneous sound effects
inline constexpr float kStereoCrossfeed = 0.30f;   // a music channel's gain in the far ear

constexpr std::uint64_t music_binding(unsigned slot) { return (std::uint64_t{9} << 32) | slot; }
using MusicReplacements = std::array<const def::PackSound*, kSongSlots>;

struct EnhancedStats {
    u64 frames = 0;               // device frames rendered
    u64 ticks = 0;                // tracker ticks run
    u64 effects_started = 0;
    u64 effects_restarted = 0;    // a trigger of an id already playing
    u64 effects_stolen = 0;       // pool full: the oldest voice replaced
    u64 late_commands = 0;        // commands submitted behind the render cursor (applied at its start)
    u64 peak_frames_limited = 0;  // frames in which the soft limiter acted
};

// The tracker as the mixer sees it (for verification and tools).
struct TrackerView {
    bool song_loaded = false;
    SequencerState state;
};

class EnhancedEngine {
public:
    // `sample_rate_hz` 8000..768000 (the device rate; below about 32000 Hz the highest notes, which
    // play their sample at up to 3.8 times 8403 Hz, need the wider, slower interpolation kernel).
    // Throws std::invalid_argument for an empty bank, a rate out of range, or a song
    // file the loader's derivation cannot describe (Module).
    EnhancedEngine(const EngineAssets& assets, u32 sample_rate_hz);
    ~EnhancedEngine();
    EnhancedEngine(EnhancedEngine&&) noexcept;
    EnhancedEngine& operator=(EnhancedEngine&&) noexcept;
    EnhancedEngine(const EnhancedEngine&) = delete;
    EnhancedEngine& operator=(const EnhancedEngine&) = delete;

    // A command at logical instant `at` (the instant the simulation emitted it), in program
    // order, `at` never decreasing. `pan` -1 (left) .. +1 (right) places a SoundEffect (the
    // effects are centred when spatial effects are off). A command behind the render cursor is
    // applied at the start of the next render (counted in stats().late_commands).
    void submit(LogicalTime at, const Command& command, float pan = 0.0f);

    // Renders interleaved stereo frames (out.size() / 2 of them; an odd trailing float is not
    // written) that cover [time(), time() + covered). Commands and tracker ticks at an instant
    // in that stretch are applied at the first frame that starts at or after it; one at its end
    // belongs to the next call.
    void render(std::span<float> out, LogicalDuration covered);

    // The logical instant the next frame starts at.
    LogicalTime time() const;

    // Gains 0..1, applied with a short ramp (no zipper noise). Defaults 1.
    void set_music_gain(float gain);
    void use_music(MusicReplacements tracks);
    void set_effects_gain(float gain);
    // Off: effects are centred (applies to effects triggered from now on). Default on.
    void set_spatial(bool on);

    // Whether the block chain is running (the original's `armed`): only then is anything audible.
    bool running() const;
    TrackerView tracker_view() const;
    const EnhancedStats& stats() const;
    u32 sample_rate() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace pre2::audio
