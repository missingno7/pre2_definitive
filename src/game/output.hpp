// What a simulation step produces besides the new GameState: the audio commands, in program
// order, and the presentation output (the Scene). The runtime stamps the commands with logical
// time and hands them to the audio engine; the renderer draws the scene.
#pragma once

#include <vector>
#include <definitive/sound_origin.h>

#include "core/int.hpp"
#include "game/scene.hpp"

namespace pre2 {

// The semantic audio commands (the numbers are those of the reconstruction's AudioCmdKind and
// of audio::CommandKind).
enum class AudioCommandKind : u8 {
    SoundEffect = 1,    // StartSoundEffect: id = effect number (the whole 16-bit word, as the original indexes)
    SongBegin = 2,      // ActivateResourceSlot, real activation: id = slot; output readiness cleared
    SongEnd = 3,        // the module of slot `id` is rebuilt and the tracker reset
    OutputStart = 4,    // StartSbBlock: the block chain (re)starts from the current play buffer
    OutputToggle = 5,   // F3: id = the new bit 0 of SoundState (1 = sound on)
    DeviceInit = 6,     // InitSoundDevices on the Sound Blaster: id = 1 when the music path is enabled
    OutputReady = 7,    // the sound update that ends ActivateResourceSlot: id = the new readiness bit
};

// Where a sound effect came from (for stereo placement by an enhanced mixer; the faithful mono
// mix ignores it).
enum class AudioSourceKind : u8 {
    None = 0,     // no position at the origin (e.g. the level-9 script)
    Player,       // the player
    Record,       // a sprite, object or pool record
    Boss,         // a boss part or body
};

struct AudioSource {
    AudioSourceKind kind = AudioSourceKind::None;
    bool screen_space = false;   // true: x, y are screen pixels (the exit tally's flight records)
    u8 slot = 0xFF;              // the render slot of a Record / Boss source (the reconstruction's
                                 // src_ref); FFh none. Observation only.
    DefSoundOrigin origin{};

    AudioSource() = default;
    AudioSource(AudioSourceKind kind, bool screen_space, i16 x, i16 y, unsigned slot = 0xff)
        : kind(kind), screen_space(screen_space), slot(static_cast<u8>(slot < 0xff ? slot : 0xff)),
          origin(def_sound_object(slot, 0, 0, 0, x, y)) {}
};

struct AudioCommand {
    AudioCommandKind kind{};
    u16 id = 0;
    AudioSource source{};
};

struct StepOutput {
    std::vector<AudioCommand> audio;   // appended in program order; drained by the runtime
    Scene scene;                       // the newest presentation output
    u64 scene_serial = 0;              // incremented by every publication (publish_gameplay_scene,
                                       // the screens' publish_screen / publish_palette)
    // Presentation only (nothing in the simulation reads it): the DAC was written instantaneously
    // since the runtime last took the palette (a mode set, a palette load, the first step of a
    // fade that did not start from the state it steps away from, fades disabled by the original's
    // option). Writes that are steps of a fade leave it alone. Game::collect_scene turns it into
    // Scene::palette_change and clears it.
    bool palette_cut = false;
    // Presentation only: what the fade in progress does next (null when none); set by the screens'
    // publications, taken by Game::collect_scene, which adds the time.
    std::shared_ptr<const PaletteAhead> palette_ahead;
};

}  // namespace pre2
