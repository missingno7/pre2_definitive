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
#include <definitive/pack.hpp>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "app/audio_pipe.hpp"
#include "app/enhanced_pipe.hpp"
#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/keys.hpp"
#include "core/logical_time.hpp"
#include "game/config.hpp"
#include "render/assets.hpp"
#include "render/frame.hpp"
#include "render/presenter.hpp"
#include "runtime/game.hpp"

namespace def { struct Diagnostics; }

namespace pre2::app {

struct SessionOptions {
    // Audio output: the device rate in Hz and channels, here or later with open_audio(); 0: not
    // decided yet (the game's blocks are kept until open_audio).
    u32 audio_rate = 0;
    int audio_channels = 2;
    double audio_target_ms = 60.0;
    float volume = 1.0f;
    std::optional<Game::DirectStart> direct_start;   // testing: start a live game at a level
    // The TRUE WIDESCREEN SIMULATION width for the first level start (320: classic).
    u16 wide_simulation_width = kClassicViewWidth;
    // The modern camera (Game::Options::modern_camera) from the start.
    bool modern_camera = false;
    // The responsive controls (Game::Options::responsive_controls) from the start.
    bool responsive_controls = false;
    // The most logical time one advance() may run (after a stall or a debugger pause the game
    // continues where it was instead of catching up in a burst).
    LogicalDuration max_step = LogicalDuration::from_ns(100'000'000);
    // Developer aid: the presentation camera's overlay (render/camera_debug.hpp) over every
    // gameplay picture.
    bool camera_debug = false;
    // Verification observes the same flow and sound commands as the standalone runtime.
    std::function<void(const FlowEvent&, const Game&)> observer;
    std::function<void(const AudioCommand&)> audio_observer;
};

// The picture: 0xFFRRGGBB pixels. pixel_aspect is the presenter's (5:6 for the 200-row pictures,
// the original's 4:3 display; 1 for the 640x480 intro picture); the display settings may show
// it otherwise (app/display_layout.hpp). `serial` changes whenever the picture does.
// The configuration the program plays with: the reference configuration, the keyboard rule of
// live play (GameConfig::load_outlasts_key) and the shipped demo kept across the late-year
// credits page (GameConfig::late_year_wait_keeps_demo). The program then sets the clock year
// from the calendar and the skippable intro from the settings (shell/main.cpp).
inline GameConfig program_config() {
    GameConfig c;
    c.load_outlasts_key = true;
    c.late_year_wait_keeps_demo = true;
    return c;
}

struct FrameView {
    int width = 0;
    int height = 0;
    std::span<const u32> xrgb;
    double pixel_aspect = 1.0;
    u64 serial = 0;
    int density = 1;
};

// Which audio the device gets. The game's audio commands reach both mixers all the time (the
// original's in the Game, the enhanced one in the session), so the choice can change during play.
struct AudioSettings {
    bool enhanced = true;
    float music_gain = 1.0f;      // 0..1, enhanced only
    float effects_gain = 1.0f;    // 0..1, enhanced only
    bool spatial = true;          // enhanced only
};

// The queue figures of the audio path in use.
struct AudioStatus {
    const AudioPipeStats* stats = nullptr;
    u32 device_rate = 0;
    std::size_t target_frames = 0;
    bool enhanced = false;
};

struct SessionStats {
    u64 steps = 0;            // advance() calls
    u64 clamped = 0;          // of which were limited to max_step
    u64 pushes = 0;           // scenes pushed to the presenter
    u64 renders = 0;          // pictures rendered
    u64 images = 0;           // of which differed from the one before
    u64 looks_ahead = 0;      // Game::look_ahead calls (PresenterSettings::run_ahead)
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

    // Optional host diagnostics, attached after platform startup.
    void set_diagnostics(def::Diagnostics* diagnostics);

    // Decides the audio output once: rate 0 = none (the game's blocks are dropped).
    void open_audio(u32 rate, int channels);

    void key(Key key, bool down);
    // Runs the game for dt of logical time (at most options.max_step).
    void advance(LogicalDuration dt);
    // The TRUE WIDESCREEN SIMULATION request (Game::request_wide_simulation): latched at the
    // game's next level start. Returns false for a width outside 320..640 in steps of 16.
    bool set_wide_simulation(u16 width) {
        ahead_known_ = false;
        return game_->request_wide_simulation(width);
    }
    // The modern camera's request (Game::request_modern_camera): latched at the game's next tick.
    void set_modern_camera(bool on) {
        game_->request_modern_camera(on);
        ahead_known_ = false;
    }
    // The responsive controls' request (Game::request_responsive_controls): in force at the next poll.
    void set_responsive_controls(bool on) {
        game_->request_responsive_controls(on);
        ahead_known_ = false;
    }
    // The presentation settings frame() uses (presentation only: the game never sees them).
    void set_presentation(const render::PresenterSettings& settings);
    const render::PresenterSettings& presentation() const { return present_; }
    // The picture for the current logical time. Renders again only when something it depends
    // on changed (a new publication, the settings, or the time when an enhancement uses it).
    const FrameView& frame();
    def::PackCatalog pack_catalog() const;
    void use_pack(std::vector<def::PackLayer> layers);
    bool has_tiles() const { return available_tiles_ != 0 || has_sprite_pack_; }
    // Audio for the device: see AudioPipe::pump. Nothing when audio is off.
    void pump_audio(std::size_t device_queued_frames, std::vector<float>& out, bool& clear_device);

    bool quit_requested() const { return game_->quit_requested(); }
    const Game& game() const { return *game_; }
    const GameConfig& config() const { return config_; }
    const SessionStats& stats() const { return stats_; }
    // The original's mixer path (always present when there is a device).
    const AudioPipe* audio() const { return audio_ ? &*audio_ : nullptr; }
    // The enhanced path: null without a device, or when the enhanced engine could not be built
    // (enhanced_audio_error() says why).
    const EnhancedPipe* enhanced_audio() const { return enhanced_ ? &*enhanced_ : nullptr; }
    const std::string& enhanced_audio_error() const { return enhanced_error_; }

    // Chooses the audio (see AudioSettings); switching crossfades over kAudioFadeMs. When the
    // enhanced engine is unavailable the original's audio plays and audio_status().enhanced is false.
    void set_audio(const AudioSettings& settings);
    const AudioSettings& audio_settings() const { return audio_settings_; }
    // The path in use; empty without a device.
    std::optional<AudioStatus> audio_status() const;
    static constexpr double kAudioFadeMs = 30.0;

private:
    // Pushes every publication since the last call (Game::take_scenes) to the presenter.
    void publish();
    void drain_audio();
    void report_steps();
    // PresenterSettings::run_ahead: gives the presenter the game's next picture. One look holds until
    // the game publishes, a key arrives or a request changes; while nothing is due within a
    // presentation delay the next frame() looks again.
    void look_ahead();

    SessionOptions options_;
    GameConfig config_;
    assets::FolderSource source_;
    assets::AssetStore store_;
    render::SpriteSource sprites_;
    std::unique_ptr<Game> game_;
    std::optional<AudioPipe> audio_;
    bool audio_decided_ = false;
    std::vector<AudioBlock> early_audio_;   // produced before open_audio
    std::optional<EnhancedPipe> enhanced_;
    std::string enhanced_error_;
    std::vector<AudioEvent> early_events_;
    audio::MusicReplacements music_packs_{};
    std::optional<unsigned> last_song_;
    AudioSettings audio_settings_;
    int channels_ = 2;
    bool audio_pumped_ = false;
    bool using_enhanced_ = false;           // the path whose output is handed out
    std::size_t fade_left_ = 0;             // frames of crossfade still to do
    std::size_t fade_total_ = 0;
    std::vector<float> faithful_out_, enhanced_out_;   // scratch

    std::unique_ptr<render::Presenter> presenter_;
    std::vector<def::PackLayer> packs_;
    def::ScenePack pack_;
    std::vector<u32> enlarged_;
    unsigned available_tiles_ = 0;
    bool has_sprite_pack_ = false;
    int resolve_pack(render::RgbFrame& image, const render::GameplayLayers& layer, LogicalTime now);
    render::PresenterSettings present_;
    LookAhead ahead_;
    bool ahead_known_ = false;              // the presenter has the next picture
    // What the shown picture was rendered from.
    std::array<render::RgbFrame, 2> pictures_;   // [0] shown, [1] scratch
    bool rendered_ = false;
    u64 rendered_pushes_ = 0;
    LogicalTime rendered_at_{};
    render::PresenterSettings rendered_settings_;
    FrameView view_;
    SessionStats stats_;
    def::Diagnostics* diagnostics_ = nullptr;
    u32 reported_step_ = 0;
};

}  // namespace pre2::app
