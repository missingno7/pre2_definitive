// The play flow: the whole program as one hierarchy of explicit state machines (originals and
// recon sources in brackets).
//
//   step_program            start-up, the level loop through the front end, the world map or
//                           CASTLE, the level start, the gameplay frames (ProgramEntry,
//                           LevelRestart, LevelStart, MainFrameLoop; c/game.c)
//     step_level_start      the level start up to the first frame
//     step_main_frame       one gameplay frame in the original order, split at its waits
//       step_level_state    a level end, a death or the ending (UpdateLevelState; c/level.c)
//         step_level_exit   the exit sequence: iris, walk, tally, walk-off
//         step_death_bounce the death bounce (PlayDeathBounce)
//         step_game_over_path the game over (GameOverPath)
//     step_enter_view       entering the view: closing bands, the view, column reveal
//     step_wipe             closing bands / column reveal (ClearStaggeredBlocks,
//                           RevealLevelColumns; c/render.c)
//     step_iris_close       the iris (RunIrisClose)
//
// Convention (runtime/screens.hpp): a machine's step runs up to its next wait and returns how it
// is paced; Pace::Done means the original routine returned, and the parent continues at the same
// logical instant. Every phase and every local that lives across a wait is in g.st.flow
// (game/flow_state.hpp).
#pragma once

#include "core/int.hpp"
#include "runtime/pace.hpp"

namespace pre2 {

struct Sim;
struct GameState;

// ---- observation (verification and tooling; never changes what the game does) --------------

enum class FlowEventKind : u8 {
    TickBegin,       // the head of a gameplay frame, before anything (the place for pokes)
    TickEnd,         // the end of a gameplay frame, after the camera shake
    SequenceBegin,   // a sequence is about to run (a level-end or death path, a cave, the game over screen)
    NestedFrameEnd,  // after a sprite pass inside a sequence
    LevelStart,      // a level is about to be loaded
    LevelEnd,        // the frame ends with a restart of the level loop (ax = the restart value)
    Respawn,         // a sequence ran and play goes on (checkpoint respawn)
    FrontEndEntry,   // the front end is entered
    FrontEndExit,    // the front end returned (also after the direct start's stand-in for it)
    EffectParticles, // before the effect particles update (the rope dots before it frees them)
};

// The nested-frame family (TRACE.md "N" records).
enum class SequenceKind : u8 { None, Exit, Bounce, Cave, GameOver };

// The level-end or death path, decided before it runs (TRACE.md "L sequence kind=").
enum class LevelPath : u8 { None, Exit, Warp, WarpReturn, Respawn, LifeLost, Ending };

struct FlowEvent {
    FlowEventKind kind = FlowEventKind::TickBegin;
    SequenceKind sequence = SequenceKind::None;
    LevelPath path = LevelPath::None;
    u16 ax = 0;      // LevelEnd: the restart value (0 the next level, 1 the front end)
};

// The observer the runtime passes down. Plain function pointer and context: the machines hold
// nothing of it in GameState.
struct FlowHooks {
    void (*notify)(void* context, const FlowEvent& event) = nullptr;
    void* context = nullptr;

    void fire(const FlowEvent& e) const {
        if (notify) notify(context, e);
    }
};

// ---- the root ------------------------------------------------------------------------------

// The whole program: the start-up, then the level loop forever (the original never ends on its
// own; Esc is the shell's quit). Never returns Pace::Done.
Pace step_program(Sim& g, const FlowHooks& hooks);

// Arms a verification direct start (Game::Options): the start-up runs without its screens and
// the first front end is replaced by the state a live game start at `level` / `expert` leaves.
void arm_direct_start(GameState& s, u8 level, bool expert);

// The frame wait's release test (timing.md 4): three timer ticks since the last frame (the
// distance of the two 16-bit counters). The scheduler resumes a Pace::Frame wait when it holds.
bool frame_wait_over(const GameState& s);

// ---- the machines (internal to the play flow; declared here for its translation units) -------

namespace play {

// The end of a frame (original: PresentFrame) is split in two: present_frame_begin (the page flip
// and the start of the frame wait; the original's test after it has identical branches) and
// wait_sound_ticks, which the caller runs in its next phase, at once and on every resume, until
// it returns Now.
void present_frame_begin(Sim& g);
// The frame wait (original: WaitSoundTicks): Pace::Now (FrameKeptPace and LastFrameTick set)
// when released, Pace::Frame while it goes on.
Pace wait_sound_ticks(Sim& g);

// The end of a level without the exit sequence: the level state reset (the caller restarts the
// level loop with 0).
void level_finish(Sim& g);

// A frame write of the play flow and the screens to render slot `slot`, with the scene identity
// rule (a)/(b) (game/scene.hpp): a new generation when the slot turns from empty to a frame or
// back.
void set_slot_frame(Sim& g, unsigned slot, u16 frame);

// The nested DrawSpriteObjects pass of a sequence and its observer point.
void nested_sprite_pass(Sim& g, const FlowHooks& hooks);

void begin_level_start(Sim& g);
Pace step_level_start(Sim& g, const FlowHooks& hooks);

void begin_main_frame(Sim& g);
Pace step_main_frame(Sim& g, const FlowHooks& hooks);   // Done: g.st.flow.frame_restart says how it ended

// The level-end and death paths (original: UpdateLevelState). begin returns false when no path
// runs (the frame continues at once). After Done: g.st.flow.frame_restart says whether the level
// loop restarts, g.st.flow.restart_ax with which value.
bool begin_level_state(Sim& g, const FlowHooks& hooks);
Pace step_level_state(Sim& g, const FlowHooks& hooks);

void begin_level_exit(Sim& g);
Pace step_level_exit(Sim& g, const FlowHooks& hooks);   // Done: frame_restart / restart_ax set

void begin_death_bounce(Sim& g);
Pace step_death_bounce(Sim& g, const FlowHooks& hooks);

void begin_game_over_path(Sim& g);
Pace step_game_over_path(Sim& g, const FlowHooks& hooks);   // Done: the level loop restarts with 1

void begin_enter_view(Sim& g);
Pace step_enter_view(Sim& g);

void begin_staggered_blocks(Sim& g);
void begin_reveal_columns(Sim& g);
Pace step_wipe(Sim& g);

void begin_iris_close(Sim& g);
Pace step_iris_close(Sim& g, const FlowHooks& hooks);

// The pot's flame on the "LEVEL COMPLETED" screen (original: AnimateTallyPotFlame, level.c).
void animate_tally_pot_flame(Sim& g);

}  // namespace play

}  // namespace pre2
