// Sound: the game's side of sound effects and music (recon c/system.c StartSoundEffect,
// ActivateResourceSlot): audio commands appended to g.out.audio and the state the game reads
// (audio.resource_flags, audio.sound_state). The tracker, mixer and device code are the audio
// engine's.
#pragma once

#include "core/int.hpp"
#include "game/output.hpp"

namespace pre2 {

struct Sim;

// Starts sound effect `id` (Original: StartSoundEffect; the effect table of SAMPLE.SQZ):
// appends AudioCommand{SoundEffect, id, source}. `source` is where the sound happens, the tag the
// reconstruction emits with it (observation and stereo placement only).
void start_sound_effect(Sim& g, u16 id, AudioSource source = {});

// Asks for the song in music slot `slot` (Original: ActivateResourceSlot). With a Sound Blaster
// (cfg.sound), unless the slot is already the active one (resource_flags bit 01h) or a demo is
// playing: makes it the active slot (bit 01h cleared on every other slot not pinned by bit 08h),
// clears sound_state bit 1, appends SongBegin and SongEnd (the engine loads the song between
// them), OutputStart when sound is on (sound_state bit 0), sets sound_state bit 1 and appends
// OutputReady. Otherwise nothing.
void activate_resource_slot(Sim& g, u8 slot);

}  // namespace pre2
