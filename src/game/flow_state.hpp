// PlayFlowState: state of the runtime play flow (owner W2-6): the lifecycle machines of
// ProgramEntry / LevelRestart / LevelStart / MainFrameLoop / UpdateLevelState and the multi-frame
// sequences they run (iris close, staggered-block wipe, column reveal, death bounce, exit walk and
// tally, pause, in-game credits, checkpoint restart, game-over path). STATE_MAP.md rows
// "PlayFlowState" list the original labels that live here (the Iris* workspace, the wipe cursors
// CS WipeColumnBase / WipeColumnOffset).
//
// Every machine is a phase plus the locals the original keeps across a wait, so the whole program
// is resumable from GameState alone (runtime/screens.hpp convention). Only one instance of each
// machine is ever active: the nesting of the original routines is static.
#pragma once

#include <array>
#include <cstddef>

#include "core/int.hpp"

namespace pre2 {

// ---- root: ProgramEntry and the LevelRestart loop (c/game.c) --------------------------------

enum class ProgramPhase : u8 {
    Entry,            // nothing run yet: ProgramEntry head
    LateYearCredits,  // in ShowLateYearCredits
    Titus,            // in ShowTitusScreen
    PresentTitle,     // in ShowPresentTitle
    Restart,          // restart_to_level loop head (restart_ax)
    FadeOut,          // LevelRestart AX != 0: in FadeOutPaletteToBlack
    FrontEnd,         // in RunFrontEnd
    LevelCheck,       // after the front end: castle gate, world map, LevelStart
    Castle,           // in the CASTLE picture and its button wait
    WorldMap,         // in ShowWorldMapScrollIn
    LevelStart,       // in the LevelStart machine
    Play,             // MainFrameLoop: one MainFrameStep machine per tick
};

// LevelStart (game.c) up to the first frame.
enum class LevelStartPhase : u8 {
    Head,         // music, video mode, LoadLevel, palette, resets
    EnterView,    // in the EnterLevelView machine
    Present,      // DrawStatusBarBackground, CopyRingWindowToPage, PresentFrame (WaitSoundTicks)
};

// MainFrameStep (game.c) with its blocking points in the original order.
enum class FramePhase : u8 {
    Head,          // tick begin .. UpdatePlayer head
    Credits,       // in TryShowCredits (credits screen and its button wait)
    PauseCheck,    // WaitWhilePaused entry test
    PauseHeld,     // WaitWhilePaused: P down, waiting for its release
    PauseReleased, // WaitWhilePaused: waiting for the next press
    PausePressed,  // WaitWhilePaused: waiting for that release
    AfterPause,    // update_player_after_pause
    Contacts,      // ProcessPlayerContacts, BuildEffectDrawList, TryCaveTrigger head
    CaveWipe,      // TryCaveTrigger: in ClearStaggeredBlocks
    CaveReveal,    // TryCaveTrigger: in RevealLevelColumns
    Draw,          // UpdateProximityTriggers .. UpdateWindAndFlakes, UpdateLevelState entry
    LevelState,    // in the UpdateLevelState machine
    Hud,           // UpdateHud, PresentFrame's flip
    Present,       // PresentFrame's WaitSoundTicks, then the tick's tail
};

// ClearStaggeredBlocks / RevealLevelColumns (render.c): one step, then two retrace waits.
enum class WipeKind : u8 { None, StaggeredBlocks, RevealColumns };
enum class WipePhase : u8 { Step, Retrace1, Retrace2 };

// EnterLevelView (level.c): ClearStaggeredBlocks, the body (present enter_level_view),
// RevealLevelColumns.
enum class EnterViewPhase : u8 { Clear, Reveal };

// RunIrisClose (render.c): one frame per retrace.
enum class IrisPhase : u8 { Start, Frame, Retrace };

// PlayDeathBounce (level.c).
enum class BouncePhase : u8 { Start, Frame, Present, Clear };

// UpdateLevelState (level.c) and the paths it runs.
enum class LevelStatePhase : u8 {
    Head,             // the priority tests
    ClearThenFinish,  // warp below 0Ah: in ClearStaggeredBlocks, then level_finish
    ClearIncrementFinish,  // continuation (level >= 0Ah): ClearStaggeredBlocks, CurrentLevel + 1, level_finish
    Exit,             // in LevelTransitionStart
    RespawnBounce,    // RespawnPath: in PlayDeathBounce
    LifeLostBounce,   // LifeLostPath: in PlayDeathBounce
    CheckpointView,   // RestartFromCheckpoint: in EnterLevelView
    GameOver,         // in GameOverPath
    Ending,           // in ShowEndingPicture
};

// LevelTransitionStart, ItemTallyPath, LevelExitNoTally (level.c).
enum class ExitPhase : u8 {
    Start,          // fade request, RunIrisClose begin
    Iris,           // in RunIrisClose
    Walk,           // walk to the exit point: one frame
    WalkPresent,    // its PresentFrame wait
    Pot,            // the pot and flame slide in
    PotPresent,
    Slide,          // ItemTallyPath: the walk to the pot
    SlidePresent,
    Tally,          // the tally flights: one frame
    TallyRetrace,   // its WaitVerticalRetrace
    WalkOffWait1,   // LevelExitNoTally: the two WaitVerticalRetrace
    WalkOffWait2,
    WalkOff,        // the walk-off: one frame
    WalkOffPresent,
    GameOver,       // demo: in GameOverPath
};

// GameOverPath (level.c).
enum class GameOverPhase : u8 { Start, IntroKeyed, Screen };

// The nested-frame kind the trace observer reports (TRACE.md "N" records).
enum class NestedKind : u8 { None, Bounce, Exit, Cave, GameOver };

inline constexpr std::size_t kIrisPointCount = 70;   // IrisPointX / IrisPointY: 70 words each

struct PlayFlowState {
    // ---- root ----------------------------------------------------------------------------
    ProgramPhase program = ProgramPhase::Entry;
    u16 restart_ax = 0;              // LevelRestart's AX (0 = enter CurrentLevel, else front end)
    // Verification direct start (Game::Options): replaces the start-up screens and one
    // RunFrontEnd by the state a live game start leaves (play_program.cpp).
    bool direct_start = false;
    u8 direct_level = 0;
    u8 direct_expert = 0;

    // ---- LevelStart ------------------------------------------------------------------------
    LevelStartPhase level_start = LevelStartPhase::Head;

    // ---- MainFrameStep -------------------------------------------------------------------
    FramePhase frame = FramePhase::Head;
    u8 cave_index = 0;               // the TryCaveTrigger hit across its two waits
    bool level_state_ran_sequence = false;   // a sequence ran inside this tick's UpdateLevelState
    bool frame_restart = false;      // the finished MainFrameStep left through UpdateLevelState CF = 1

    // ---- ClearStaggeredBlocks / RevealLevelColumns ---------------------------------------
    WipeKind wipe = WipeKind::None;
    WipePhase wipe_phase = WipePhase::Step;
    // WipeColumnBase (cs:3052) / WipeColumnOffset (cs:3050). ClearStaggeredBlocks keeps the
    // base relative to DisplayPage here (the page offset is presentation; only the band number
    // matters); RevealLevelColumns uses the original values (column byte offsets).
    u16 wipe_column_base = 0;
    u16 wipe_column_offset = 0;

    // ---- EnterLevelView --------------------------------------------------------------------
    EnterViewPhase enter_view = EnterViewPhase::Clear;

    // ---- RunIrisClose workspace (ds:2DC0..2DD2, 6A88, 6B14; image values 0) ---------------
    IrisPhase iris = IrisPhase::Start;
    u16 iris_speed = 0;
    u16 iris_speed_counter = 0;
    u16 iris_bottom_row = 0;
    u16 iris_center_y = 0;
    u16 iris_center_x = 0;
    u16 iris_span_x = 0;
    u16 iris_prev_point_y = 0;
    u16 iris_angle_index = 0;
    u16 iris_radius = 0;
    u16 iris_scan_row = 0;
    // IrisPointX shares its 140 bytes with BuildDecorList's pointer list (quirk, effects.md 7);
    // the iris never reads an IrisPointX entry it did not write in the same frame (a stale
    // IrisPointY match after the last point ends the scan before the X read), so the decor list
    // writes are not mirrored here.
    std::array<u16, kIrisPointCount> iris_point_x{};
    std::array<u16, kIrisPointCount> iris_point_y{};

    // ---- PlayDeathBounce -------------------------------------------------------------------
    BouncePhase bounce = BouncePhase::Start;
    u8 bounce_frames = 0;            // frames done of the 3Ch

    // ---- UpdateLevelState ------------------------------------------------------------------
    LevelStatePhase level_state = LevelStatePhase::Head;
    u16 level_state_ax = 0;          // AX of the routine (1 at loc_4C99, 0 on the exit paths)

    // ---- LevelTransitionStart / ItemTallyPath / LevelExitNoTally --------------------------
    ExitPhase exit = ExitPhase::Start;
    u8 exit_moving = 0;              // the walk's "moving" count of the current frame
    u16 tally_cursor = 0;            // DI of ItemTallyPath: the next ItemTallyCounts index

    // ---- GameOverPath ----------------------------------------------------------------------
    GameOverPhase game_over = GameOverPhase::Start;

    // ---- observer bookkeeping (never read by the game) ------------------------------------
    NestedKind nested = NestedKind::None;
};

}  // namespace pre2
