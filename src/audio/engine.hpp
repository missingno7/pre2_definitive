// The Prehistorik 2 audio engine: the original tracker and mixer, driven by semantic commands.
//
// The tracker, mixer and loader are core/ (rebuilt from pre2_recon commit 314aa21537ec5cef0872
// native/audio*.c on typed state). The engine has no clock, no threads and no device. It owns
// every byte of playback state. The runtime
//   - feeds it commands, in program order, as the simulation emits them;
//   - runs the audio block clock on logical time and calls mix_block() at every block boundary.
// Faithful PCM is unsigned 8-bit mono, 168 samples per block, one sample per 119 us
// (8403.36 Hz), silence 00h.
//
// Two engines never share state.
#pragma once

#include <array>
#include <memory>
#include <optional>
#include <span>

#include "core/int.hpp"
#include "core/logical_time.hpp"

namespace pre2::audio {

inline constexpr int kBlockSamples = kAudioBlockSamples;   // 168
inline constexpr int kSongSlots = 18;                       // resource slots 0..17
inline constexpr int kSfxCount = 11;                        // effect numbers 0..10
inline constexpr int kTailBytes = 16;

using PcmBlock = std::array<u8, kBlockSamples>;
using Tail = std::array<u8, kTailBytes>;

// The module file of each resource slot (the ASM resource table as the reconstruction's
// native/audio_assets.c names it); nullptr: the slot holds no music.
inline constexpr std::array<const char*, kSongSlots> kSongFiles = {
    "PRES.TRK", "CODE.TRK", "CARTE.TRK", "PRESENTA.TRK", "GLACE.TRK",
    nullptr, nullptr, nullptr, nullptr, "MINES.TRK", "MYSTERY.TRK",
    nullptr, nullptr, "MONSTER.TRK", "FINAL.TRK",
    "BRAVO.TRK", "KOOL.TRK", "BOULA.TRK"};

// Length in bytes of each sound effect in the converted bank (the original's effect length table).
inline constexpr std::array<u16, kSfxCount> kSfxLengths = {
    0x188e, 0x1c80, 0x235e, 0x19e6, 0x0ab2, 0x0912, 0x0000, 0x35d2, 0x06c4, 0x1c86, 0x0e2e};

// What one module slot is made of. All spans are only read during construction.
struct SongFile {
    std::span<const u8> decoded;   // the SQZ-decoded .TRK (a ProTracker module); empty: no music
    // The file as stored (SQZ-packed). The original's loader copies a fixed 105B0h window, so
    // bytes past the decoded module are the decoder's input; the mixer or the sequencer can
    // read them. Optional: when empty that region is zero (only BOULA's order 128 and
    // end-of-sample overreads can tell the difference; see README.md).
    std::span<const u8> packed;
};

struct EngineAssets {
    std::span<const u8> sample_bank;               // decoded SAMPLE.SQZ
    std::array<SongFile, kSongSlots> songs{};      // indexed by resource slot
};

// The semantic commands (the reconstruction's AudioCmdKind, same numbers).
enum class CommandKind : u16 {
    SoundEffect = 1,    // StartSoundEffect: id = effect number (the whole 16-bit word, as the original indexes)
    SongBegin = 2,      // ActivateResourceSlot, real activation: output readiness cleared
    SongEnd = 3,        // the module of slot `id` is rebuilt and the tracker reset (order 0, row 0, speed 6)
    OutputStart = 4,    // StartSbBlock: the block chain (re)starts from the current play buffer
    OutputToggle = 5,   // F3: id = the new bit 0 of SoundState (1 = sound on)
    DeviceInit = 6,     // InitSoundDevices on the Sound Blaster: id = 1 when the music path is enabled
    OutputReady = 7,    // resource_sound_update (also on /B): id = the new readiness bit
};

struct Command {
    CommandKind kind{};
    u16 id = 0;
    // SongEnd / DeviceInit only: the sixteen bytes of stale loader padding that follow the
    // last sample of the module (resp. of the effect bank). Absent: the reference constants.
    std::optional<Tail> tail;

    static Command sound_effect(u16 id) { return {CommandKind::SoundEffect, id, {}}; }
    static Command song_begin(u16 slot) { return {CommandKind::SongBegin, slot, {}}; }
    static Command song_end(u16 slot) { return {CommandKind::SongEnd, slot, {}}; }
    static Command output_start() { return {CommandKind::OutputStart, 0, {}}; }
    static Command output_toggle(bool on) { return {CommandKind::OutputToggle, on ? u16{1} : u16{0}, {}}; }
    static Command device_init(bool music_enabled) { return {CommandKind::DeviceInit, music_enabled ? u16{1} : u16{0}, {}}; }
    static Command output_ready(bool ready) { return {CommandKind::OutputReady, ready ? u16{1} : u16{0}, {}}; }
};

struct CommandResult {
    bool accepted = true;               // false: unknown kind, or SongEnd for a slot without music
    std::optional<PcmBlock> block;      // OutputStart: the block published now (the stale play buffer)
};

class Engine {
public:
    // Throws std::invalid_argument when the bank is empty or does not fit the original's 64 KiB
    // converted allocation. A song larger than the module window is truncated as the loader does.
    explicit Engine(const EngineAssets& assets);
    ~Engine();
    Engine(Engine&&) noexcept;
    Engine& operator=(Engine&&) noexcept;
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Applies one command at the current logical instant. Every trigger must be reported,
    // including identical repeats: the original has one replaceable effect voice and the last
    // trigger before a mix wins. OutputStart restarts the block chain: the runtime schedules
    // the next boundary one block period (kAudioBlock) after this instant.
    CommandResult apply(const Command& command);

    // True while a block boundary is pending (the chain was started and not stopped).
    bool block_chain_armed() const;

    // The block boundary: advances the tracker one tick (music enabled), mixes the next block
    // and publishes the previously prepared one. Returns nullopt, and stops the chain, when the
    // chain is not armed or the output is gated off (no device, not ready, or F3 off); an
    // OutputStart then restarts it. A block published in a chain that continues is the
    // boundary's block; its logical start time is the boundary instant.
    std::optional<PcmBlock> mix_block();

    // Verification only: read-only views of the engine's private state (not a stable interface).
    // The data segment is reconstructed from the typed state (core/data_segment.hpp) and valid
    // until the next apply() or mix_block().
    struct DebugView {
        std::span<const u8> data;     // 64 KiB, laid out like the audio part of the original DATA
        std::span<const u8> module;   // the destructive playback image of the current module
        std::span<const u8> sample;   // the converted effect bank
    };
    DebugView debug_view() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace pre2::audio
