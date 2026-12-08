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

// One PCM block of the faithful output with its logical start time.
struct AudioBlock {
    LogicalTime start{};
    audio::PcmBlock pcm{};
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
    };

    // `store` must outlive the Game. Decodes all 16 levels, then runs the program up to its first
    // wait at logical time 0.
    Game(const assets::AssetStore& store, const GameConfig& config);
    Game(const assets::AssetStore& store, const GameConfig& config, Options options);
    ~Game();
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    void key_event(Key key, bool down);
    void advance(LogicalDuration dt);

    const GameState& state() const { return *st_; }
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

private:
    Sim sim();
    void run_machine();
    void drain_audio();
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
    bool quit_requested_ = false;
};

}  // namespace pre2
