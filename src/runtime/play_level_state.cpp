// What happens when a level ends or the hero dies, as explicit machines: the choice of path
// (original: UpdateLevelState), the death bounce (PlayDeathBounce), the restart from the
// checkpoint (RespawnPath, RestartFromCheckpoint), a life lost (LifeLostPath) and the game over
// (GameOverPath). The exit sequence is play_exit.cpp's, the ending picture the screens'.
// recon c/level.c; level-progression.md 2-7, timing.md 7.
#include "core/trap.hpp"
#include "game/effects.hpp"
#include "game/level.hpp"
#include "game/objects.hpp"
#include "game/pickups.hpp"
#include "game/player.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/sound.hpp"
#include "game/tables/level.hpp"
#include "game/wind.hpp"
#include "runtime/play.hpp"
#include "runtime/screens.hpp"

namespace pre2::play {

namespace {

constexpr u8 kBounceFrames = 60;
constexpr u8 kMusicGameOver = 17;           // resource slot of BOULA.TRK
constexpr u16 kDeathFrame = 0x21;
constexpr u16 kGameOverHeroFrame = 0x0D;

// The death bounce: the hero's upward speed starts at 15 and drops by 1 before each move (the
// first move is 14 pixels up), down to a fall of at most 16 pixels a frame; the hero drifts 5
// pixels a frame toward the middle of the view.
constexpr i16 kBounceJumpSpeed = 15;
constexpr int kBounceMaxFallSpeed = 16;
constexpr i16 kBounceDriftSpeed = 5;

// The routine's answer to the frame: whether the frame ends with a restart of the level loop,
// and where it goes.
void finish(Sim& g, bool restart, LevelRestart level_restart) {
    PlayFlowState& f = g.st.flow;
    f.frame_restart = restart;
    f.level_restart = level_restart;
    f.level_state = LevelStatePhase::Head;
    f.nested = SequenceKind::None;
}

// Pickups that come back after a death even when collected: the four weapons, the first hang
// glider type, the grenade and the bomb. The original compares the type's low byte.
bool returns_after_death(u16 frame) {
    const u8 type = static_cast<u8>(frame - pickup::kTypeBase);
    return pickup::weapon_of(type) || type == pickup::kFirstGlider || type == pickup::kGrenade || type == pickup::kBomb;
}

// Original: RestartFromCheckpoint, up to its EnterLevelView. What was collected and which secret
// cells were revealed is noted, the level is reset, the hero goes to the checkpoint.
// The original keeps the note over ItemTallyCounts..ItemTotal and CellChangeMarks (STATE_MAP
// "Aliasing"); the tally is cleared by the ResetItemTally that ends the routine either way.
void begin_checkpoint_restart(Sim& g) {
    GameState& s = g.st;
    for (std::size_t k = 0; k < assets::kPickupCount; ++k) s.respawn.source_frames[k] = s.live.pickups[k].frame;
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
    for (std::size_t k = 0; k < assets::kPickupCount; ++k) {
        assets::Pickup& pickup = s.live.pickups[k];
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
    const LifeOutcome outcome = s.per_life.outcome;   // as the frame left it
    const bool level_ends = outcome.level_end != LevelEnd::None;

    LevelPath path = LevelPath::None;
    if (outcome.level_end == LevelEnd::Exit) path = LevelPath::Exit;
    else if (level_ends) path = on_world_map(s.game.current_level) ? LevelPath::Warp : LevelPath::WarpReturn;
    else if (outcome.respawn.due()) path = LevelPath::Respawn;
    else if (outcome.game_end == GameEnd::GameOver) path = LevelPath::LifeLost;
    else if (outcome.game_end == GameEnd::Ending) path = LevelPath::Ending;
    if (path == LevelPath::None) {
        return false;
    }

    FlowEvent e;
    e.kind = FlowEventKind::SequenceBegin;
    e.sequence = level_ends ? SequenceKind::Exit : SequenceKind::Bounce;
    e.path = path;
    hooks.fire(e);
    f.nested = level_ends ? SequenceKind::Exit : SequenceKind::Bounce;
    f.level_state_ran_sequence = true;

    if (!level_ends) {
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

    if (outcome.level_end != LevelEnd::Exit) {   // a warp
        const u8 level = s.game.current_level;
        if (on_world_map(level)) {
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
        const u8 back = tables::kWarpReverseScan[static_cast<std::size_t>(level - kWorldMapLevels)];
        if (!on_world_map(back)) unreachable_quirk("UpdateLevelState: warp return scan past WarpLevelTable (R11)");
        s.game.current_level = back;
    }
    // An exit, or the way back from a bonus room: the exit sequence. An exit that the contact
    // rules remapped to level 10 or above (into the second part of a stage) skips it: the bands
    // close and level + 1 starts.
    if (!on_world_map(s.game.current_level)) {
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
            finish(g, true, LevelRestart::EnterLevel);
            return Pace::Done;
        }
        case LevelStatePhase::ClearIncrementFinish: {
            const Pace p = step_wipe(g);
            if (p != Pace::Done) return p;
            ++s.game.current_level;
            level_finish(g);
            finish(g, true, LevelRestart::EnterLevel);
            return Pace::Done;
        }
        case LevelStatePhase::Exit: {
            const Pace p = step_level_exit(g, hooks);
            if (p != Pace::Done) return p;
            finish(g, f.frame_restart, f.level_restart);
            return Pace::Done;
        }
        case LevelStatePhase::RespawnBounce: {
            // Original: RespawnPath. After the bounce: the game over in a demo or when an end
            // signal is set as well, else the restart from the checkpoint.
            const Pace p = step_death_bounce(g, hooks);
            if (p != Pace::Done) return p;
            if (s.input_log.demo_playback != 0 || s.per_life.outcome.game_end != GameEnd::None) {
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
            finish(g, false, LevelRestart::EnterLevel);
            return Pace::Done;
        }
        case LevelStatePhase::GameOver: {
            const Pace p = step_game_over_path(g, hooks);
            if (p != Pace::Done) return p;
            finish(g, true, LevelRestart::FrontEnd);
            return Pace::Done;
        }
        case LevelStatePhase::Ending: {
            const Pace p = step_show_ending_picture(g);
            if (p != Pace::Done) return p;
            finish(g, true, ending_restart_value(g));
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
    start_sound_effect(g, Sfx::DeathBounce, AudioSource{AudioSourceKind::Player, false, hero.x, hero.y});
    hero.blink = 0;
    set_slot_frame(g, kSlotPlayer, kDeathFrame);
    hero.vel_y = kBounceJumpSpeed;
    // The middle of the view: half the view's width right of the camera (an unsigned compare).
    const u16 view_middle = static_cast<u16>(camera_px_x(s) + s.view.geo.width_px / 2);
    hero.vel_x = as_unsigned(hero.x) < view_middle ? kBounceDriftSpeed : i16{-kBounceDriftSpeed};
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
            set_slot_frame(g, kSlotOverlay, kSlotFree);
            update_dust(g);
            update_objects(g);
            update_player_projectiles(g);
            update_burst_particles(g);
            tick_score_popups(g);
            animate_tiles(g);
            redraw_overlay_tiles(g);
            copy_ring_window_to_page(g);
            plot_rope_dots(g);
            nested_sprite_pass(g, hooks);
            draw_foreground_over_sprites(g);
            update_flies(g);
            step_wind(g);
            update_snow(g);
            present_frame_begin(g);
            f.bounce = BouncePhase::Present;
            break;
        case BouncePhase::Present: {
            const Pace w = wait_sound_ticks(g);
            if (w != Pace::Now) return w;
            hero.x += hero.vel_x;
            int rise = hero.vel_y - 1;   // y grows down: up is positive here
            if (rise < -kBounceMaxFallSpeed) rise = -kBounceMaxFallSpeed;
            hero.vel_y = wrap16(rise);
            hero.y = wrap16(hero.y - rise);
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
    g.st.flow.nested = SequenceKind::GameOver;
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
