// Sound: what the game does when it starts a sound effect or asks for a piece of music (audio.md
// 5-7; recon c/system.c StartSoundEffect, ActivateResourceSlot). The tracker, mixer and output
// device are the audio engine's: here only the commands that drive it and the state the game
// reads back.
#include "game/sound.hpp"

#include "core/trap.hpp"
#include "game/catalog_content.hpp"
#include "game/levels.hpp"
#include "game/pools.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"

namespace pre2 {

namespace {

// ResourceFlags bits of a music slot.
constexpr u8 kSlotActive = 0x01;   // the song playing (or last loaded)
constexpr u8 kSlotPinned = 0x08;   // keeps its active bit when another song starts

// SoundState bits.
constexpr u8 kOutputOn = 0x01;      // the player's sound switch (F3)
constexpr u8 kSongStarted = 0x02;   // a song is loaded and its output may run

void emit(Sim& g, AudioCommandKind kind, u16 id) {
    AudioSource source;
    if (kind == AudioCommandKind::SongBegin) source.origin = def_sound_origin(DEF_SOUND_MUSIC);
    g.out.audio.push_back(AudioCommand{kind, id, source});
}

std::uint64_t definition(const GameState& state, unsigned slot) {
    const auto [role, i] = role_of(slot);
    if (role == SlotRole::Player) return content::player;
    if (role == SlotRole::BossPart)
        return state.level.loaded_level == kLevelTower ? content::tree : content::gorilla;
    if (role == SlotRole::Creature) {
        const auto owner = creature_at(state, i).owner.index;
        if (owner < std::size(state.live.spawners.records)) {
            const unsigned kind = state.live.spawners.records[owner].kind & assets::kSpawnerKindMask;
            if (kind < tables::kCreatureHandlers.size())
                return content::creature + unsigned(tables::kCreatureHandlers[kind]);
        }
    }
    return content::sprite_role + unsigned(role);
}

// The song in `slot` becomes the active one and starts from its beginning: loading and
// rebuilding the module is the audio engine's work between SongBegin and SongEnd; then the
// output restarts (it runs only while the player's sound switch is on).
void start_song(Sim& g, u8 slot) {
    auto& flags = g.st.audio.resource_flags;
    flags[slot] = static_cast<u8>(flags[slot] | kSlotActive);
    for (std::size_t other = 0; other < kResourceSlotCount; ++other) {
        if (other != slot && !(flags[other] & kSlotPinned)) flags[other] = static_cast<u8>(flags[other] & ~kSlotActive);
    }
    g.st.audio.sound_state = static_cast<u8>(g.st.audio.sound_state & ~kSongStarted);
    emit(g, AudioCommandKind::SongBegin, slot);
    emit(g, AudioCommandKind::SongEnd, slot);
    if (g.st.audio.sound_state & kOutputOn) emit(g, AudioCommandKind::OutputStart, 0);
    g.st.audio.sound_state = static_cast<u8>(g.st.audio.sound_state | kSongStarted);
    emit(g, AudioCommandKind::OutputReady, 1);
}

}  // namespace

// Original: StartSoundEffect. The effect voice is the audio engine's; the command carries the
// effect number and the source position the reconstruction tags it with.
void start_sound_effect(Sim& g, Sfx id, AudioSource source) {
    if (source.kind != AudioSourceKind::None) {
        const unsigned slot = source.kind == AudioSourceKind::Player ? kSlotPlayer : source.origin.slot;
        const auto type = definition(g.st, slot);
        const auto identity = type == content::gorilla
            ? def::VisualId{content::gorilla_root_slot, g.st.present.slot_generation[kSlotBossPart0]}
            : visual_id(slot, g.st.present.slot_generation.at(slot), slot_world_object(g.st, slot));
        source.origin.slot = identity.slot;
        source.origin.generation = identity.generation;
        source.origin.epoch = g.st.present.level_epoch;
        source.origin.definition = type;
    }
    g.out.audio.push_back(AudioCommand{AudioCommandKind::SoundEffect, static_cast<u16>(id), source});
}

// Original: ActivateResourceSlot. Music needs a Sound Blaster (cfg.sound; STATE_MAP: the
// device plumbing is not state). The original's /B option, which would only restart the output,
// is off in every configuration GameConfig expresses.
void activate_resource_slot(Sim& g, u8 slot) {
    if (slot >= kResourceSlotCount) unreachable_quirk("ActivateResourceSlot: slot beyond the 18-entry resource table");
    if (!g.cfg.sound) return;
    if (g.st.audio.resource_flags[slot] & kSlotActive) return;   // already playing: it plays on
    if (g.st.input_log.demo_playback == 1) return;                // a demo keeps the music
    start_song(g, slot);
}

}  // namespace pre2
