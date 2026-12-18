// Sequencer: the original's music sequencer for the enhanced engine. The same semantics as the
// faithful core's tracker (core/tracker.cpp, TrackerTick / ProcessChannelCell); it is not a
// ProTracker player. One call to tick() is one tracker tick, which the original makes once per
// 168-sample block (19992 us).
//
// What it does, and what it deliberately does not:
//  - effect A (volume slide), B (position jump), C (set volume), D (pattern break) and F (always
//    the speed, never a tempo) are executed; every other effect is ignored (no arpeggio, no
//    portamento, no vibrato, no extended effects);
//  - an instrument number restarts the sample and loads its volume; a note alone only changes
//    the pitch step (from the original's own table);
//  - the row advances every `speed` ticks; at row 64 the order advances, and wraps to 0 when its
//    low byte exceeds the song length (so the orders 0..song length are played);
//  - nothing is range checked, as in the original: an order position beyond the table, a
//    pattern beyond the pattern count and a row beyond 63 read what follows (Module).
// All arithmetic is that of the original's 8- and 16-bit registers, so the same inputs give the
// same state at every tick (the parity test compares it with the faithful engine).
#pragma once

#include <array>

#include "audio/module.hpp"
#include "core/int.hpp"

namespace pre2::audio {

// One channel's state. The faithful fields: ChannelInstrument, ChannelEffect, ChannelNote,
// ChannelStep, ChannelVolume, ChannelVolumeSlide. `restarted` is set by the tick that restarted
// the sample (an instrument number in the cell).
struct SequencerChannel {
    u16 instrument = 0;       // zero-based index of the current instrument
    u16 effect = 0;           // last effect word (command << 8 | parameter)
    u16 note = 0;             // note index 1..36, 0 = none yet (the step then stays 0)
    u16 step = 0;             // signed 8.8 increment on one sample per 119 us: the playback rate is
                              // 1 + step / 256 samples per output sample (0 = the rate of C-2)
    u16 volume = 0;           // 0..40h (the raw instrument volume until the first slide/set)
    u16 volume_slide = 0;     // 16-bit signed per-tick slide
    bool restarted = false;   // this tick restarted the sample from its start
    bool started = false;     // an instrument has been selected since the song began
};

struct SequencerState {
    u8 speed = 6;
    u8 tick_count = 1;
    u16 order = 0;
    u16 row = 0;
    std::array<SequencerChannel, Module::kMaxChannels> channels{};
};

class Sequencer {
public:
    // `module` must outlive the sequencer.
    explicit Sequencer(const Module& module) : module_(&module) {}

    // Order 0, row 0, speed 6, ticks 1, channels silent: the state a song starts in.
    void reset() { state_ = SequencerState{}; }

    // One tracker tick. Returns true when a row was processed (the tick countdown reached 0).
    bool tick();

    const SequencerState& state() const { return state_; }
    const Module& module() const { return *module_; }
    // The cell position of the row the last row-processing tick read (for analysis).
    u8 processed_pattern() const { return processed_pattern_; }
    u16 processed_row() const { return processed_row_; }

private:
    void process_cell(u16 pattern_offset, unsigned channel);

    const Module* module_;
    SequencerState state_;
    u8 processed_pattern_ = 0;
    u16 processed_row_ = 0;
    u8 current_pattern_ = 0;
};

}  // namespace pre2::audio
