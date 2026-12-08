// GameSession: the playable game for the shell. Owns the asset store, the Game, the render
// assets, the presented picture and the audio pipe. No SDL, no clock of its own: the shell
// measures elapsed time, converts it to logical time and calls advance().
#pragma once

#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "app/audio_pipe.hpp"
#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/keys.hpp"
#include "core/logical_time.hpp"
#include "game/config.hpp"
#include "render/assets.hpp"
#include "render/frame.hpp"
#include "runtime/game.hpp"

namespace pre2::app {

struct SessionOptions {
    // Audio output: the device rate in Hz and channels, here or later with open_audio(); 0: not
    // decided yet (the game's blocks are kept until open_audio).
    u32 audio_rate = 0;
    int audio_channels = 2;
    double audio_target_ms = 60.0;
    float volume = 1.0f;
    std::optional<Game::DirectStart> direct_start;   // testing: start a live game at a level
    // The most logical time one advance() may run (after a stall or a debugger pause the game
    // continues where it was instead of catching up in a burst).
    LogicalDuration max_step = LogicalDuration::from_ns(100'000'000);
};

// The newest picture: 0xFFRRGGBB pixels, shown 4:3 (320x200 with pixel aspect 5:6, the
// 640x480 intro picture square). `serial` changes whenever the picture does.
struct FrameView {
    int width = 0;
    int height = 0;
    std::span<const u32> xrgb;
    double pixel_aspect = 1.0;
    u64 serial = 0;
};

struct SessionStats {
    u64 steps = 0;            // advance() calls
    u64 clamped = 0;          // of which were limited to max_step
    u64 renders = 0;          // scenes rendered
    u64 images = 0;           // of which gave a new picture
    u64 audio_blocks = 0;     // faithful PCM blocks produced by the game
};

class GameSession {
public:
    // Reads the game files in `data_dir` and starts the program (or the direct start). Throws
    // assets::AssetError when a file is missing or corrupt.
    GameSession(const std::filesystem::path& data_dir, const GameConfig& config, const SessionOptions& options);
    ~GameSession();
    GameSession(const GameSession&) = delete;
    GameSession& operator=(const GameSession&) = delete;

    // Decides the audio output once: rate 0 = none (the game's blocks are dropped).
    void open_audio(u32 rate, int channels);

    void key(Key key, bool down);
    // Runs the game for dt of logical time (at most options.max_step).
    void advance(LogicalDuration dt);
    // The newest picture; renders the scene only when the program stepped since the last call
    // (and converts it only when the picture differs).
    const FrameView& frame();
    // Audio for the device: see AudioPipe::pump. Nothing when audio is off.
    void pump_audio(std::size_t device_queued_frames, std::vector<float>& out, bool& clear_device);

    bool quit_requested() const { return game_->quit_requested(); }
    const Game& game() const { return *game_; }
    const SessionStats& stats() const { return stats_; }
    const AudioPipe* audio() const { return audio_ ? &*audio_ : nullptr; }

private:
    void drain_audio();

    SessionOptions options_;
    assets::FolderSource source_;
    assets::AssetStore store_;
    std::vector<assets::LevelAssets> levels_;   // the render's copy, all 16 levels
    render::SpriteSource sprites_;
    std::unique_ptr<Game> game_;
    std::optional<AudioPipe> audio_;
    bool audio_decided_ = false;
    std::vector<AudioBlock> early_audio_;   // produced before open_audio

    std::array<render::IndexedFrame, 2> frames_;   // [0] shown, [1] scratch
    std::vector<u32> xrgb_;
    FrameView view_;
    bool dirty_ = true;
    u64 seen_turn_ = 0, seen_retrace_ = 0;   // scheduler counters at the last advance
    SessionStats stats_;
};

}  // namespace pre2::app
