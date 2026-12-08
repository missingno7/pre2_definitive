// Sound: the game-side effects of StartSoundEffect and ActivateResourceSlot (recon c/system.c;
// audio.md 5-7). The tracker, mixer, DMA and DSP work is the audio engine's: here only the
// commands it is driven by and the state the logic reads.
#include "game/sound.hpp"

#include "core/trap.hpp"
#include "game/sim.hpp"

namespace pre2 {

namespace {

void emit(Sim& g, AudioCommandKind kind, u16 id) {
    g.out.audio.push_back(AudioCommand{kind, id, AudioSource{}});
}

// resource_sound_update (loc_046F): the tail of ActivateResourceSlot.
void resource_sound_update(Sim& g) {
    if (g.st.audio.sound_state & 1) emit(g, AudioCommandKind::OutputStart, 0);   // StartSbBlock
    g.st.audio.sound_state = static_cast<u8>(g.st.audio.sound_state | 2);
    emit(g, AudioCommandKind::OutputReady, 1);
}

// activate_slot_body (loc_0300..loc_0482): mark the slot active, then the module rebuild, which
// is the engine's (SongBegin before the page-in, SongEnd after the rebuild).
void activate_slot_body(Sim& g, u8 slot) {
    auto& flags = g.st.audio.resource_flags;
    flags[slot] = static_cast<u8>(flags[slot] | 1);
    for (std::size_t di = 0; di < kResourceSlotCount; ++di) {
        if (di != slot && !(flags[di] & 8)) flags[di] = static_cast<u8>(flags[di] & 0xFE);
    }
    g.st.audio.sound_state = static_cast<u8>(g.st.audio.sound_state & 0xFD);
    emit(g, AudioCommandKind::SongBegin, slot);
    // PageInResource and the module rebuild: no game state (the module image is the engine's).
    emit(g, AudioCommandKind::SongEnd, slot);
    resource_sound_update(g);
}

}  // namespace

// StartSoundEffect (MODULE1 cs:0282): the effect voice is the engine's; the command carries the
// whole DX and the source position the reconstruction tags it with.
void start_sound_effect(Sim& g, u16 id, AudioSource source) {
    g.out.audio.push_back(AudioCommand{AudioCommandKind::SoundEffect, id, source});
}

// ActivateResourceSlot (MODULE1 cs:02CC). SbDetected is cfg.sound (STATE_MAP: the Sb* plumbing is
// not state; the reference machine has a Sound Blaster). OptionBits 40h (/B) is clear in every
// configuration GameConfig expresses, so the real activation path is taken.
void activate_resource_slot(Sim& g, u8 slot) {
    if (slot >= kResourceSlotCount) unreachable_quirk("ActivateResourceSlot: slot beyond the 18-entry resource table");
    if (!g.cfg.sound) return;
    if (g.st.audio.resource_flags[slot] & 1) return;       // already the active slot
    if (g.st.input_log.demo_playback == 1) return;         // the music does not change in a demo
    activate_slot_body(g, slot);
}

}  // namespace pre2
