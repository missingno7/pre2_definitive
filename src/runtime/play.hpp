// The play flow: the whole program as one hierarchy of explicit state machines (owner W2-6).
//
//   step_program            ProgramEntry, the LevelRestart loop (restart_to_level), LevelStart,
//                           MainFrameLoop (recon c/game.c)
//     step_level_start      LevelStart up to the first frame
//     step_main_frame       one MainFrameStep in the original order, split at its waits
//       step_level_state    UpdateLevelState and its paths (recon c/level.c)
//         step_level_exit   LevelTransitionStart, ItemTallyPath, LevelExitNoTally
//         step_death_bounce PlayDeathBounce
//         step_game_over_path GameOverPath
//     step_enter_view       EnterLevelView: ClearStaggeredBlocks, the body, RevealLevelColumns
//     step_wipe             ClearStaggeredBlocks / RevealLevelColumns (recon c/render.c)
//     step_iris_close       RunIrisClose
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
    TickBegin,       // MainFrameStep head, before anything (the place for pokes)
    TickEnd,         // after UpdateCameraShake
    SequenceBegin,   // a sequence is about to run (UpdateLevelState path, cave, game-over screen)
    NestedFrameEnd,  // after a DrawSpriteObjects pass inside a sequence
    LevelStart,      // LoadLevel entry
    LevelEnd,        // UpdateLevelState returned CF = 1 (ax = its AX); the tick ends there
    Respawn,         // UpdateLevelState returned CF = 0 after a sequence (checkpoint respawn)
    FrontEndEntry,   // RunFrontEnd is entered
    FrontEndExit,    // RunFrontEnd returned (also after the direct start's stand-in for it)
    EffectParticles, // MainFrameStep: UpdateEffectParticles entry (the chain dots before it frees them)
};

// The nested-frame family (TRACE.md "N" records).
enum class SequenceKind : u8 { None, Exit, Bounce, Cave, GameOver };

// UpdateLevelState's path, predicted before the call (TRACE.md "L sequence kind=").
enum class LevelPath : u8 { None, Exit, Warp, WarpReturn, Respawn, LifeLost, Ending };

struct FlowEvent {
    FlowEventKind kind = FlowEventKind::TickBegin;
    SequenceKind sequence = SequenceKind::None;
    LevelPath path = LevelPath::None;
    u16 ax = 0;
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

// The whole program: ProgramEntry, then the LevelRestart loop forever (the original never returns
// to DOS on its own; ESC is the shell's quit). Never returns Pace::Done.
Pace step_program(Sim& g, const FlowHooks& hooks);

// Arms a verification direct start (Game::Options): ProgramEntry runs without its screens and
// the first RunFrontEnd is replaced by the state a live game start at `level` / `expert` leaves.
void arm_direct_start(GameState& s, u8 level, bool expert);

// WaitSoundTicks' release test (timing.md 4): |LastFrameTick - TimerTickCount| >= 3 (16-bit,
// sign folded). The scheduler resumes a Pace::Frame wait when this holds.
bool frame_wait_over(const GameState& s);

// SetLevelVideoMode (cs:447D) is the present module's (game/present.hpp set_level_video_mode).

// ---- the machines (internal to the play flow; declared here for its translation units) -------

namespace play {

// PresentFrame (MODULE2 cs:44FB) is split as present_frame_begin (FlipDisplayPage; WaitSoundTicks'
// FrameKeptPace = 0; the dead FrameKeptPace test has identical branches) and wait_sound_ticks,
// which the caller calls in its next phase, at once and on every resume, until it returns Now.
void present_frame_begin(Sim& g);
// WaitSoundTicks (MODULE1 cs:1C6F) after its FrameKeptPace = 0: Pace::Now (FrameKeptPace,
// LastFrameTick set) when released, Pace::Frame while the wait goes on.
Pace wait_sound_ticks(Sim& g);

// loc_4F65 (level.c level_finish): ResetLevelState, then AX = 0, CF = 1.
void level_finish(Sim& g);

// A frame-word write of the play flow to render slot `slot`, with the scene identity rule (a)/(b)
// (game/scene.hpp): a new generation when the slot turns from empty to a frame or back.
void set_slot_frame(Sim& g, unsigned slot, u16 frame);

// The nested DrawSpriteObjects pass of a sequence and its observer point.
void nested_sprite_pass(Sim& g, const FlowHooks& hooks);

void begin_level_start(Sim& g);
Pace step_level_start(Sim& g, const FlowHooks& hooks);

void begin_main_frame(Sim& g);
Pace step_main_frame(Sim& g, const FlowHooks& hooks);   // Done: g.st.flow.frame_restart says how it ended

// UpdateLevelState (MODULE3 cs:4C69). begin returns false when no path runs (CF = 0, AX = 1, no
// sequence: the tick continues at once). After Done: g.st.flow.frame_restart = CF and
// g.st.flow.restart_ax = AX.
bool begin_level_state(Sim& g, const FlowHooks& hooks);
Pace step_level_state(Sim& g, const FlowHooks& hooks);

void begin_level_exit(Sim& g);
Pace step_level_exit(Sim& g, const FlowHooks& hooks);   // Done: frame_restart / restart_ax set

void begin_death_bounce(Sim& g);
Pace step_death_bounce(Sim& g, const FlowHooks& hooks);

void begin_game_over_path(Sim& g);
Pace step_game_over_path(Sim& g, const FlowHooks& hooks);   // Done: AX = 1, CF = 1

void begin_enter_view(Sim& g);
Pace step_enter_view(Sim& g);

void begin_staggered_blocks(Sim& g);
void begin_reveal_columns(Sim& g);
Pace step_wipe(Sim& g);

void begin_iris_close(Sim& g);
Pace step_iris_close(Sim& g, const FlowHooks& hooks);

// AnimateTallyPotFlame (MODULE3 cs:51F6, level.c).
void animate_tally_pot_flame(Sim& g);

}  // namespace play

}  // namespace pre2
