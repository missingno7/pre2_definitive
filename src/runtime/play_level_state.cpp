// What happens when a level ends or the hero dies, as explicit machines: the choice of path
// (original: UpdateLevelState), the death bounce (PlayDeathBounce), the restart from the
// checkpoint (RespawnPath, RestartFromCheckpoint), a life lost (LifeLostPath) and the game over
// (GameOverPath). The exit sequence is play_exit.cpp's, the ending picture the screens'.
// recon c/level.c; level-progression.md 2-7, timing.md 7.
#include "core/trap.hpp"
#include "game/effects.hpp"
#include "game/level.hpp"
#include "game/objects.hpp"
#include "game/player.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/sound.hpp"
#include "game/tables/level.hpp"
#include "runtime/play.hpp"
#include "runtime/screens.hpp"

namespace pre2::play {

namespace {

constexpr u8 kBounceFrames = 60;
constexpr u16 kSoundDeathBounce = 7;
constexpr u8 kMusicGameOver = 17;           // resource slot of BOULA.TRK
constexpr u8 kFirstBonusLevel = 10;         // levels 10..15: bonus rooms, second parts, the final run
constexpr u16 kDeathFrame = 0x21;
constexpr u16 kGameOverHeroFrame = 0x0D;
// UpdateLevelState's answers (level_end_mode, end_signal).
constexpr u8 kLevelEndExit = 1;             // level_end_mode 2 and up: a warp
constexpr u8 kEndSignalLifeLost = 1;
constexpr u8 kEndSignalEnding = 0xFF;

// The death bounce: the hero's upward speed starts at 15 and drops by 1 before each move (the
// first move is 14 pixels up), down to a fall of at most 16 pixels a frame; the hero drifts 5
// pixels a frame toward the middle of the view.
constexpr u16 kBounceJumpSpeed = 15;
constexpr int kBounceMaxFallSpeed = 16;
constexpr u16 kBounceDriftSpeed = 5;

// The routine's answer to the frame: whether the frame ends with a restart of the level loop
// (CF in the original) and the restart value (AX: 0 the next level, 1 the front end).
void finish(Sim& g, bool restart, u16 restart_value) {
    PlayFlowState& f = g.st.flow;
    f.frame_restart = restart;
    f.restart_ax = restart_value;
    f.level_state_ax = restart_value;
    f.level_state = LevelStatePhase::Head;
    f.nested = NestedKind::None;
}

// Pickup kinds (frame - 0x35, a byte; items-and-scoring.md 3) that come back after a death even
// when collected: the four weapons (0x0D, 0xB6, 0x2C, 0xE0), the first vehicle kind (0x41), the
// smart bomb (0xA9) and the transmute (0xAA).
bool returns_after_death(u16 frame) {
    const u8 kind = static_cast<u8>(frame - 0x35u);
    return kind == 0x0D || kind == 0x2C || kind == 0x41 || kind == 0xA9 || kind == 0xAA || kind == 0xB6 || kind == 0xE0;
}

// Original: RestartFromCheckpoint, up to its EnterLevelView. What was collected and which secret
// cells were revealed is noted, the level is reset, the hero goes to the checkpoint.
// The original keeps the note over ItemTallyCounts..ItemTotal and CellChangeMarks (STATE_MAP
// "Aliasing"); the tally is cleared by the ResetItemTally that ends the routine either way.
void begin_checkpoint_restart(Sim& g) {
    GameState& s = g.st;
    for (std::size_t k = 0; k < assets::kEffectSourceCount; ++k) s.respawn.source_frames[k] = s.live.effect_sources[k].frame;
    for (std::size_t k = 0; k < assets::kCellChangeCount; ++k) {
        s.respawn.cell_live[k] = s.live.cell_changes[k].cell != assets::kCellConsumed ? u8{1} : u8{0};
    }
    reset_level_state(g);
    s.slots.player.x = s.level.checkpoint_x;
    s.slots.player.y = s.level.checkpoint_y;
    view_checkpoint(g);
    begin_enter_view(g);
}

// RestartFromCheckpoint after EnterLevelView: the pickups collected stay collected (except those
// that return), the revealed secret cells stay revealed, and the tally of the level is lost.
void finish_checkpoint_restart(Sim& g) {
    GameState& s = g.st;
    for (std::size_t k = 0; k < assets::kEffectSourceCount; ++k) {
        assets::EffectSource& pickup = s.live.effect_sources[k];
        if (returns_after_death(pickup.frame)) continue;
        pickup.frame = s.respawn.source_frames[k];
    }
    for (std::size_t k = 0; k < assets::kCellChangeCount; ++k) {
        if (s.respawn.cell_live[k] == 0) s.live.cell_changes[k].cell = assets::kCellConsumed;
    }
    reset_item_tally(s);
}

}  // namespace

// The end of a level that does not go through the exit sequence: the level state reset.
void level_finish(Sim& g) { reset_level_state(g); }

// ---- the choice of path --------------------------------------------------------------------------

// Original: UpdateLevelState. In order: a level end (an exit or a warp), then a respawn after a
// death, then a life lost, then the ending; with none of them the frame goes on. Runs the chosen
// path up to its first wait.
bool begin_level_state(Sim& g, const FlowHooks& hooks) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    f.level_state_ran_sequence = false;
    const u8 end_mode = s.per_life.level_end_mode;
    const u8 respawn = s.per_life.respawn_state;
    const u8 end_signal = s.per_life.end_signal;

    LevelPath path = LevelPath::None;
    if (end_mode == kLevelEndExit) path = LevelPath::Exit;
    else if (end_mode > kLevelEndExit) path = s.game.current_level < kFirstBonusLevel ? LevelPath::Warp : LevelPath::WarpReturn;
    else if (respawn == 1) path = LevelPath::Respawn;
    else if (end_signal == kEndSignalLifeLost) path = LevelPath::LifeLost;
    else if (end_signal == kEndSignalEnding) path = LevelPath::Ending;
    if (path == LevelPath::None) {
        f.level_state_ax = 1;
        return false;
    }

    FlowEvent e;
    e.kind = FlowEventKind::SequenceBegin;
    e.sequence = end_mode != 0 ? SequenceKind::Exit : SequenceKind::Bounce;
    e.path = path;
    hooks.fire(e);
    f.nested = end_mode != 0 ? NestedKind::Exit : NestedKind::Bounce;
    f.level_state_ran_sequence = true;

    if (end_mode == 0) {
        f.level_state_ax = 1;
        if (path == LevelPath::Respawn) {
            begin_death_bounce(g);
            f.level_state = LevelStatePhase::RespawnBounce;
        } else if (path == LevelPath::LifeLost) {
            begin_death_bounce(g);
            f.level_state = LevelStatePhase::LifeLostBounce;
        } else {
            begin_show_ending_picture(g);
            f.level_state = LevelStatePhase::Ending;
        }
        return true;
    }

    if (end_mode > kLevelEndExit) {
        const u8 level = s.game.current_level;
        if (level < kFirstBonusLevel) {
            // A warp into a bonus room: no exit sequence, the bands close and the room starts.
            const u8 destination = tables::kWarpLevelTable[level];
            if (destination >= kLevelCount) unreachable_quirk("UpdateLevelState: warp from a level without a WarpLevelTable destination");
            s.game.current_level = destination;
            begin_staggered_blocks(g);
            f.level_state = LevelStatePhase::ClearThenFinish;
            return true;
        }
        // The way back out of a bonus room: the level that warps there.
        // quirk (unresolved.md R11): the original finds it with an unbounded equality scan of
        // WarpLevelTable; its result is the scan distance (tables::kWarpReverseScan). From levels
        // 13 and 15 the scan ends outside the table: no warp exists on those levels.
        const u8 back = tables::kWarpReverseScan[static_cast<std::size_t>(level - kFirstBonusLevel)];
        if (back >= kFirstBonusLevel) unreachable_quirk("UpdateLevelState: warp return scan past WarpLevelTable (R11)");
        s.game.current_level = back;
    }
    // An exit, or the way back from a bonus room: the exit sequence. An exit that the contact
    // rules remapped to level 10 or above (into the second part of a stage) skips it: the bands
    // close and level + 1 starts.
    f.level_state_ax = 0;
    if (s.game.current_level >= kFirstBonusLevel) {
        begin_staggered_blocks(g);
        f.level_state = LevelStatePhase::ClearIncrementFinish;
        return true;
    }
    begin_level_exit(g);
    f.level_state = LevelStatePhase::Exit;
    return true;
}

Pace step_level_state(Sim& g, const FlowHooks& hooks) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    for (;;) {
        switch (f.level_state) {
        case LevelStatePhase::Head:
            unreachable_quirk("step_level_state without begin_level_state");
        case LevelStatePhase::ClearThenFinish: {
            const Pace p = step_wipe(g);
            if (p != Pace::Done) return p;
            level_finish(g);
            finish(g, true, 0);
            return Pace::Done;
        }
        case LevelStatePhase::ClearIncrementFinish: {
            const Pace p = step_wipe(g);
            if (p != Pace::Done) return p;
            ++s.game.current_level;
            level_finish(g);
            finish(g, true, 0);
            return Pace::Done;
        }
        case LevelStatePhase::Exit: {
            const Pace p = step_level_exit(g, hooks);
            if (p != Pace::Done) return p;
            finish(g, f.frame_restart, f.restart_ax);
            return Pace::Done;
        }
        case LevelStatePhase::RespawnBounce: {
            // Original: RespawnPath. After the bounce: the game over in a demo or when an end
            // signal is set as well, else the restart from the checkpoint.
            const Pace p = step_death_bounce(g, hooks);
            if (p != Pace::Done) return p;
            if (s.input_log.demo_playback != 0 || s.per_life.end_signal != 0) {
                begin_game_over_path(g);
                f.level_state = LevelStatePhase::GameOver;
            } else {
                begin_checkpoint_restart(g);
                f.level_state = LevelStatePhase::CheckpointView;
            }
            break;
        }
        case LevelStatePhase::LifeLostBounce: {
            // Original: LifeLostPath.
            const Pace p = step_death_bounce(g, hooks);
            if (p != Pace::Done) return p;
            begin_game_over_path(g);
            f.level_state = LevelStatePhase::GameOver;
            break;
        }
        case LevelStatePhase::CheckpointView: {
            const Pace p = step_enter_view(g);
            if (p != Pace::Done) return p;
            finish_checkpoint_restart(g);
            finish(g, false, 0);
            return Pace::Done;
        }
        case LevelStatePhase::GameOver: {
            const Pace p = step_game_over_path(g, hooks);
            if (p != Pace::Done) return p;
            finish(g, true, 1);
            return Pace::Done;
        }
        case LevelStatePhase::Ending: {
            const Pace p = step_show_ending_picture(g);
            if (p != Pace::Done) return p;
            finish(g, true, static_cast<u16>(ending_restart_value(g)));
            return Pace::Done;
        }
        }
    }
}

// ---- the death bounce ----------------------------------------------------------------------------

// Original: PlayDeathBounce, up to its first frame: the death sound at the hero, the death frame,
// the jump up, the drift toward the middle of the view.
void begin_death_bounce(Sim& g) {
    GameState& s = g.st;
    PlayerSlot& hero = s.slots.player;
    start_sound_effect(g, kSoundDeathBounce, AudioSource{AudioSourceKind::Player, false, static_cast<i16>(hero.x), static_cast<i16>(hero.y)});
    hero.blink = 0;
    set_slot_frame(g, kSlotPlayer, kDeathFrame);
    hero.vel_y = kBounceJumpSpeed;
    // The middle of the view: half the view's width right of the camera (an unsigned compare).
    const u16 view_middle = static_cast<u16>(camera_px_x(s) + s.view.geo.width_px / 2);
    hero.vel_x = hero.x < view_middle ? kBounceDriftSpeed : static_cast<u16>(-kBounceDriftSpeed);
    s.flow.bounce = BouncePhase::Frame;
    s.flow.bounce_frames = 0;
}

// 60 gameplay frames (2.47 s) in which the world keeps moving without input, contacts, camera or
// HUD; then the closing bands.
Pace step_death_bounce(Sim& g, const FlowHooks& hooks) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    PlayerSlot& hero = s.slots.player;
    for (;;) {
        switch (f.bounce) {
        case BouncePhase::Start:
            begin_death_bounce(g);
            break;
        case BouncePhase::Frame:
            set_slot_frame(g, kSlotAttack, kSlotFree);
            update_popup_ring(g);
            update_objects(g);
            update_player_projectiles(g);
            update_burst_particles(g);
            tick_debris_slots(g);
            animate_tiles(g);
            redraw_overlay_tiles(g);
            copy_ring_window_to_page(g);
            update_effect_particles(g);
            nested_sprite_pass(g, hooks);
            draw_foreground_over_sprites(g);
            update_fireflies(g);
            update_wind_and_flakes(g);
            present_frame_begin(g);
            f.bounce = BouncePhase::Present;
            break;
        case BouncePhase::Present: {
            const Pace w = wait_sound_ticks(g);
            if (w != Pace::Now) return w;
            hero.x = static_cast<u16>(hero.x + hero.vel_x);
            int rise = static_cast<i16>(hero.vel_y) - 1;   // y grows down: up is positive here
            if (rise < -kBounceMaxFallSpeed) rise = -kBounceMaxFallSpeed;
            hero.vel_y = static_cast<u16>(rise);
            hero.y = static_cast<u16>(hero.y - rise);
            ++f.bounce_frames;
            if (f.bounce_frames < kBounceFrames) {
                f.bounce = BouncePhase::Frame;
                break;
            }
            begin_staggered_blocks(g);
            f.bounce = BouncePhase::Clear;
            break;
        }
        case BouncePhase::Clear: {
            const Pace w = step_wipe(g);
            if (w != Pace::Done) return w;
            f.bounce = BouncePhase::Start;
            return Pace::Done;
        }
        }
    }
}

// ---- the game over -------------------------------------------------------------------------------

void begin_game_over_path(Sim& g) { g.st.flow.game_over = GameOverPhase::Start; }

namespace {

// The observation point at the game over screen's entry (FlowEventKind::SequenceBegin).
void fire_game_over_screen(const FlowHooks& hooks) {
    FlowEvent e;
    e.kind = FlowEventKind::SequenceBegin;
    e.sequence = SequenceKind::GameOver;
    hooks.fire(e);
}

void start_game_over_screen(Sim& g, const FlowHooks& hooks) {
    activate_resource_slot(g, kMusicGameOver);
    g.st.flow.nested = NestedKind::GameOver;
    fire_game_over_screen(hooks);
    begin_run_game_over_screen(g);
    g.st.flow.game_over = GameOverPhase::Screen;
}

}  // namespace

// Original: GameOverPath. The intro picture when its secret keys are held, the game over music
// and screen; then the hero's frame, level 0, score 0, the extra-life progress 0 and the whole
// tally cleared.
Pace step_game_over_path(Sim& g, const FlowHooks& hooks) {
    PlayFlowState& f = g.st.flow;
    for (;;) {
        switch (f.game_over) {
        case GameOverPhase::Start:
            // The widescreen simulation goes back to the authored 320-pixel stage first.
            view_stage(g);
            if (begin_try_show_intro_keyed(g)) {
                f.game_over = GameOverPhase::IntroKeyed;
                break;
            }
            start_game_over_screen(g, hooks);
            break;
        case GameOverPhase::IntroKeyed: {
            const Pace p = step_try_show_intro_keyed(g);
            if (p != Pace::Done) return p;
            start_game_over_screen(g, hooks);
            break;
        }
        case GameOverPhase::Screen: {
            const Pace p = step_run_game_over_screen(g);
            if (p == Pace::Frame) {
                // The game over screen's frame wait follows its sprite pass: the observer's
                // nested-frame point.
                FlowEvent e;
                e.kind = FlowEventKind::NestedFrameEnd;
                e.sequence = SequenceKind::GameOver;
                hooks.fire(e);
            }
            if (p != Pace::Done) return p;
            set_slot_frame(g, kSlotPlayer, kGameOverHeroFrame);
            game_over_path_reset(g.st);
            f.game_over = GameOverPhase::Start;
            return Pace::Done;
        }
        }
    }
}

}  // namespace pre2::play
