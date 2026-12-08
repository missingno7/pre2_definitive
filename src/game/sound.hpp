// Sound: the game-side effects of the sound routines of c/system.c (StartSoundEffect,
// ActivateResourceSlot): audio commands appended to g.out.audio and the state the logic reads
// (audio.resource_flags, audio.sound_state). The tracker, mixer and device code are the audio
// backend's (machine: dropped here). Owner W2-6.
#pragma once

#include "core/int.hpp"
#include "game/output.hpp"

namespace pre2 {

struct Sim;

// StartSoundEffect (cs:0282) with the source tag the reconstruction emits just before it
// (audio_source): appends AudioCommand{SoundEffect, id, source}. `id` is the whole DX.
void start_sound_effect(Sim& g, u16 id, AudioSource source = {});

// ActivateResourceSlot (cs:02CC): with cfg.sound (a Sound Blaster), the slot not active
// (resource_flags bit 01h) and DemoPlayback != 1: marks `slot` active (bit 01h cleared on every
// other unpinned slot), clears sound_state bit 1, appends SongBegin, SongEnd and OutputReady
// (sound_state bit 1 set; OutputStart when bit 0 is set). Otherwise nothing.
void activate_resource_slot(Sim& g, u8 slot);

}  // namespace pre2
