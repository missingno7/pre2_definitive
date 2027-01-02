// The faithful core of the audio engine: the original's tracker, mixer and module loader on typed
// state (state.hpp). Engine (audio/engine.cpp) drives it with the semantic commands and owns the
// block chain.
#pragma once

#include <span>

#include "audio/core/state.hpp"

namespace pre2::audio::core {

// One tracker tick: volume slides, then, when the tick count runs out, one row of the four
// channels. Original: TrackerTick, ProcessChannelCell and the effect handlers.
void tracker_tick(State& s);

// Mixes the next block into the mix buffer (s.blocks.mix): the effect voice, then the music
// channels when the music path is on. Original: SbMixBlock, MixChannel.
void mix_block(State& s);

// Converts the effect bank into s.effect_bank: every byte of the whole paragraph allocation (the
// bank and up to sixteen padding bytes of 0) becomes (b + 80h) >> 2. False when it does not fit
// the original's 64 KiB segment. Original: the SB branch of InitSoundDevices.
bool load_effect_bank(State& s, std::span<const u8> bank);

// Starts effect `id` (0..10) in the one effect voice. Original: StartSoundEffect.
void start_effect(State& s, u16 id);

// Loads a module into the module window and resets the song. `decoded` is the SQZ-decoded TRK,
// `packed` the file as stored (may be empty), `tail` the sixteen bytes after the last sample.
// Original: PageInResource and ActivateResourceSlot.
void load_song(State& s, std::span<const u8> decoded, std::span<const u8> packed, std::span<const u8, kTailBytes> tail);

}  // namespace pre2::audio::core
