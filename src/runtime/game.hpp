// Game: the whole program as the caller sees it (docs/ARCHITECTURE.md "Lifecycle and time").
//
// It owns the GameState, the preloaded assets of all 16 levels, the GameConfig, the step output,
// the logical clocks and the audio engine. The caller feeds key events and moves logical time;
// nothing else moves it. A run is a function of the configuration and the input schedule (key
// events and the logical instants they arrive at): how advance() is chunked changes nothing.
//
// Event-loop rules:
//  - advance(dt) processes every clock event at or before now + dt (inclusive). All events of one
//    instant are applied first, in the tie order timer tick, retrace, audio block (the reference
//    machine delivers its IRQs in that order); then the play flow runs until it waits.
//  - key_event() acts at the current logical instant, after every event of that instant (advance
//    is inclusive): the keyboard byte, its audio commands, then the play flow (a key event ends
//    a Pace::Turn wait).
//  - Audio commands are applied to the engine at the instant the simulation emits them, in
//    program order. OutputStart's stale block starts at that instant and restarts the block clock
//    (next boundary one kAudioBlock later); at each boundary mix_block(); a disarmed chain stops
//    the clock until the next OutputStart.
//  - File loads take no logical time: every level is decoded before the program starts.
#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "assets/store.hpp"
#include "audio/engine.hpp"
#include "core/keys.hpp"
#include "core/logical_time.hpp"
#include "game/config.hpp"
#include "game/output.hpp"
#include "game/sim.hpp"
#include "game/state.hpp"
#include "runtime/play.hpp"
#include "runtime/scheduler.hpp"

namespace pre2 {

// A picture with the logical instant at which the program published it.
struct ScenePublication {
    LogicalTime at{};
    Scene scene{};
};

// One PCM block of the faithful output with its logical start time.
struct AudioBlock {
    LogicalTime start{};
    audio::PcmBlock pcm{};
};

// One audio command with the logical instant it was emitted at, for an enhanced audio engine (the
// faithful engine inside Game has applied it already). `pan` is the stereo position of a sound
// effect with a source: -1 (left edge of the 320-pixel view) .. +1 (right edge), from the source's
// screen position at the trigger; 0 and `positioned` false when the effect has no position.
struct AudioEvent {
    LogicalTime at{};
    AudioCommand command{};
    float pan = 0.0f;
    bool positioned = false;
};

// The audio engines' inputs from the game's assets and commands (shared by the faithful engine in
// Game and the enhanced one in the app).
audio::EngineAssets engine_assets(const assets::AssetStore& store);
audio::Command engine_command(const AudioCommand& c);

// The next picture before its time (Game::look_ahead): a copy of the game run on by its own rules.
class LookAhead {
public:
    const Scene& scene() const { return out_.scene; }
    LogicalTime at() const { return sched_.now; }   // when the game will publish it

private:
    friend class Game;
    std::unique_ptr<GameState> st_;   // kept between calls, so that a look allocates nothing
    StepOutput out_;
    Scheduler sched_;
};

class Game {
public:
    struct DirectStart {
        u8 level = 0;
        bool expert = false;
    };
    struct Options {
        // Verification: skip the start-up screens and the first front end; start a live game at
        // this level (the state RunFrontEnd leaves for it).
        std::optional<DirectStart> direct_start;
        // Verification and tooling: called at the play flow's observation points. Must not
        // change what the game does.
        std::function<void(const FlowEvent&, const Game&)> observer;
        // Verification and tooling: every audio command, in program order, when the runtime
        // hands it to the engine (with an observer, before each observation point).
        std::function<void(const AudioCommand&)> audio_observer;
        // Rule events needed by the original-state comparison.
        std::function<void(const RuleObservation&, const GameState&)> rule_observer;
        // Presentation: keep every publication for take_scenes() (the last one of each instant).
        // Off by default: a caller that only reads scene() needs no history.
        bool collect_scenes = false;
        // Presentation: keep every audio command with its instant for take_audio_events().
        // Off by default, like collect_scenes.
        bool collect_audio_events = false;
        // The TRUE WIDESCREEN SIMULATION (game/view.hpp, docs/WIDESCREEN_SIMULATION.md): the
        // view width requested for the first LevelStart. 320 is the classic game.
        u16 wide_simulation_width = kClassicViewWidth;
        // The MODERN CAMERA (game/view.hpp ModernCamera): requested from the start.
        bool modern_camera = false;
        // The responsive controls (game/controls.hpp): requested from the start.
        bool responsive_controls = false;
        // Check that each live sprite slot changes generation when its occupancy changes.
#ifdef NDEBUG
        bool check_slot_identities = false;
#else
        bool check_slot_identities = true;
#endif
    };

    // `store` must outlive the Game. Decodes all 16 levels, then runs the program up to its first
    // wait at logical time 0.
    Game(const assets::AssetStore& store, const GameConfig& config);
    Game(const assets::AssetStore& store, const GameConfig& config, Options options);
    ~Game();
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    void key_event(Key key, bool down);
    void discard_input(std::span<const u8> held_sources);
    void advance(LogicalDuration dt);

    // The next picture the program will publish if no input comes before it, when it does so
    // within `limit` from now (inclusive). It is not an estimate: a copy of the game runs the same
    // rules, so it is the picture take_scenes() will give, at the same instant. The game itself
    // is not touched; the audio commands of the copy are dropped. A picture that `on_screen` (when
    // given) says is the one shown already is passed over: the program publishes some again
    // unchanged. False: nothing is published in that time (or the copy met a trap, which the game
    // then meets itself).
    bool look_ahead(LogicalDuration limit, LookAhead& ahead, const std::function<bool(const Scene&)>& on_screen = {}) const;

    const GameState& state() const { return *st_; }
    std::span<const assets::LevelAssets> levels() const { return levels_; }
    // Verification only (pokes at FlowEventKind::TickBegin).
    GameState& debug_state() { return *st_; }
    // Verification only: one keyboard byte at FlowEventKind::TickBegin (KeyboardIsr's effects,
    // as an IRQ1 delivered just before the tick; the play flow is not run).
    void debug_keyboard_byte(u8 code);
    const Scene& scene() const { return out_.scene; }
    LogicalTime now() const { return sched_.now; }
    const Scheduler& scheduler() const { return sched_; }
    // ESC was pressed (KeyboardIsr's quit path): the shell ends the program.
    bool quit_requested() const { return quit_requested_; }
    // The PCM blocks produced since the last call, in time order.
    std::vector<AudioBlock> take_audio();
    // Options::collect_audio_events: the audio commands since the last call, in program order.
    std::vector<AudioEvent> take_audio_events();
    // Options::collect_scenes: the publications since the last call, in time order. A picture
    // is published when the program puts it on screen (page flip, transition step, HUD copy,
    // palette change); several publications of one instant give one entry, the last.
    std::vector<ScenePublication> take_scenes();
    // The session consumes these in place to reuse the publication buffer on the next step.
    std::span<const ScenePublication> pending_scenes() const { return scenes_out_; }
    void clear_scenes() { scenes_out_.clear(); }

    // The TRUE WIDESCREEN SIMULATION request: 320 (classic) or 336..640 in steps of 16. A run
    // input like a key event: it is latched at the next LevelStart (never inside a level; demos
    // always run at 320). Returns false, changing nothing, for any other width.
    bool request_wide_simulation(u16 width);
    // The simulation's current view width in pixels: 320, or the latched widescreen width while
    // a widescreen level runs (the camera's view spans camera_px_x .. + view_width()).
    u16 view_width() const { return st_->view.geo.width_px; }
    // The MODERN CAMERA request (game/view.hpp ModernCamera, project's own rule): the dead-zone
    // camera drives the simulation's own camera. A run input like a key event: latched at the
    // head of the next gameplay tick and at every LevelStart, so it may change during play;
    // demos always run the original camera.
    void request_modern_camera(bool on) { st_->view.modern.requested = on; }
    // The responsive controls' request (game/controls.hpp, project's own): the hero's inputs are
    // worked out from the presses since the last frame. A run input like a key event, in force from
    // the next poll; demos always run the original controls.
    void request_responsive_controls(bool on) { st_->controls.requested = on; }

private:
    Sim sim();
    void run_machine();
    void drain_audio();
    void collect_scene();
    void on_clock_event(Scheduler::Event event, LogicalTime at);
    static void notify(void* context, const FlowEvent& event);

    const assets::AssetStore& store_;
    GameConfig cfg_;
    Options options_;
    std::vector<assets::LevelAssets> levels_;
    SimAssets sim_assets_;
    std::unique_ptr<GameState> st_;
    StepOutput out_;
    Scheduler sched_;
    audio::Engine engine_;
    std::vector<AudioBlock> audio_out_;
    std::vector<AudioEvent> audio_events_;
    std::vector<ScenePublication> scenes_out_;
    u64 scene_seen_ = 0;               // StepOutput::scene_serial at the last collect_scene
    std::array<assets::Rgb6, 256> newest_palette_{};   // the palette of the newest collected publication
    std::array<assets::Rgb6, 256> prior_palette_{};    // the palette before the newest collected entry
    // Keep the optional diagnostic after the hot scheduler and output storage.
    std::unique_ptr<SlotIdentityCheck> slot_identity_check_;
    bool quit_requested_ = false;
};

}  // namespace pre2
