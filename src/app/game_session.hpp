// GameSession: the playable game for the shell. Owns the asset store, the Game, the presenter
// (render/presenter.hpp), the presented picture and the audio pipe. No SDL, no clock of its own:
// the shell measures elapsed time, converts it to logical time and calls advance().
//
// Every scene the game publishes is pushed to the presenter with the logical time it was
// published; frame() renders the picture for the current logical time with the presentation
// settings in force. With every enhancement off (render::PresenterSettings{}) the picture is
// the faithful one.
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
#include "render/presenter.hpp"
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

// The picture: 0xFFRRGGBB pixels. pixel_aspect is the presenter's (5:6 for the 200-row pictures,
// the original's 4:3 display; 1 for the 640x480 intro picture); the display settings may show
// it otherwise (app/display_layout.hpp). `serial` changes whenever the picture does.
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
    u64 pushes = 0;           // scenes pushed to the presenter
    u64 renders = 0;          // pictures rendered
    u64 images = 0;           // of which differed from the one before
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
    // The presentation settings frame() uses (presentation only: the game never sees them).
    void set_presentation(const render::PresenterSettings& settings);
    const render::PresenterSettings& presentation() const { return present_; }
    // The picture for the current logical time. Renders again only when something it depends
    // on changed (a new publication, the settings, or the time when an enhancement uses it).
    const FrameView& frame();
    // Audio for the device: see AudioPipe::pump. Nothing when audio is off.
    void pump_audio(std::size_t device_queued_frames, std::vector<float>& out, bool& clear_device);

    bool quit_requested() const { return game_->quit_requested(); }
    const Game& game() const { return *game_; }
    const GameConfig& config() const { return config_; }
    const SessionStats& stats() const { return stats_; }
    const AudioPipe* audio() const { return audio_ ? &*audio_ : nullptr; }

private:
    // Pushes every publication since the last call (Game::take_scenes) to the presenter.
    void publish();
    void drain_audio();

    SessionOptions options_;
    GameConfig config_;
    assets::FolderSource source_;
    assets::AssetStore store_;
    std::vector<assets::LevelAssets> levels_;   // the render's copy, all 16 levels
    render::SpriteSource sprites_;
    std::unique_ptr<Game> game_;
    std::optional<AudioPipe> audio_;
    bool audio_decided_ = false;
    std::vector<AudioBlock> early_audio_;   // produced before open_audio

    std::unique_ptr<render::Presenter> presenter_;
    render::PresenterSettings present_;
    // What the shown picture was rendered from.
    std::array<render::RgbFrame, 2> pictures_;   // [0] shown, [1] scratch
    bool rendered_ = false;
    u64 rendered_pushes_ = 0;
    LogicalTime rendered_at_{};
    render::PresenterSettings rendered_settings_;
    FrameView view_;
    SessionStats stats_;
};

}  // namespace pre2::app
