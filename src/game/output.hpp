// What a simulation step produces besides the new GameState: the audio commands, in program
// order, and the presentation output (the Scene). The runtime stamps the commands with logical
// time and hands them to the audio engine; the renderer draws the scene.
#pragma once

#include <vector>

#include "core/int.hpp"
#include "game/scene.hpp"

namespace pre2 {

// The semantic audio commands (the numbers are those of the reconstruction's AudioCmdKind and
// of audio::CommandKind).
enum class AudioCommandKind : u8 {
    SoundEffect = 1,    // StartSoundEffect: id = effect number (the whole DX, as the original indexes)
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
    i16 x = 0;                   // the source's position in pixels at the trigger
    i16 y = 0;
    u8 slot = 0xFF;              // the render slot of a Record / Boss source (the reconstruction's
                                 // src_ref); FFh none. Observation only.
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
};

}  // namespace pre2
