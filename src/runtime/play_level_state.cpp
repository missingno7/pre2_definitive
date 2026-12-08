// UpdateLevelState and its paths as explicit machines (recon c/level.c UpdateLevelState,
// level_finish, PlayDeathBounce, RespawnPath, LifeLostPath, GameOverPath, RestartFromCheckpoint;
// ShowEndingPicture is the screens module's). level-progression.md 2, timing.md 7.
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

constexpr u8 kBounceFrames = 0x3C;
constexpr u16 kSoundDeathBounce = 7;
constexpr u8 kGameOverMusicSlot = 0x11;
constexpr u8 kFirstBonusLevel = 0x0A;

// The routine's return: CF and AX as LevelRestart consumes them.
void finish(Sim& g, bool cf, u16 ax) {
    PlayFlowState& f = g.st.flow;
    f.frame_restart = cf;
    f.restart_ax = ax;
    f.level_state_ax = ax;
    f.level_state = LevelStatePhase::Head;
    f.nested = NestedKind::None;
}

// RestartFromCheckpoint (level.c) up to its EnterLevelView: the snapshot of the effect-source frame
// words and of the live cell-change records, ResetLevelState, PlayerX/Y = the checkpoint.
// The original keeps the snapshot over ItemTallyCounts..ItemTotal and CellChangeMarks (STATE_MAP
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

// RestartFromCheckpoint after EnterLevelView: the snapshot back, except the sources whose current
// frame byte (frame - 35h) is one of the dropped kinds; the cell records that were consumed at the
// death are consumed again; ResetItemTally with ES = DATA (the routine sets it).
void finish_checkpoint_restart(Sim& g) {
    GameState& s = g.st;
    for (std::size_t k = 0; k < assets::kEffectSourceCount; ++k) {
        assets::EffectSource& src = s.live.effect_sources[k];
        const u8 dl = static_cast<u8>(src.frame - 0x35u);
        if (dl == 0x0D || dl == 0x2C || dl == 0x41 || dl == 0xA9 || dl == 0xAA || dl == 0xB6 || dl == 0xE0) continue;
        src.frame = s.respawn.source_frames[k];
    }
    for (std::size_t k = 0; k < assets::kCellChangeCount; ++k) {
        if (s.respawn.cell_live[k] == 0) s.live.cell_changes[k].cell = assets::kCellConsumed;
    }
    reset_item_tally(s);
}

}  // namespace

// loc_4F65: ResetLevelState (the caller returns AX = 0, CF = 1).
void level_finish(Sim& g) { reset_level_state(g); }

// ---- UpdateLevelState ----------------------------------------------------------------------------

// UpdateLevelState (MODULE3 cs:4C69): the priority tests (LevelEndMode first; with it zero
// RespawnState, then EndSignal) and the head of the chosen path, up to its first wait.
bool begin_level_state(Sim& g, const FlowHooks& hooks) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    f.level_state_ran_sequence = false;
    const u8 mode = s.per_life.level_end_mode;
    const u8 rs = s.per_life.respawn_state;
    const u8 es = s.per_life.end_signal;

    LevelPath path = LevelPath::None;
    if (mode == 1) path = LevelPath::Exit;
    else if (mode >= 2) path = s.game.current_level < kFirstBonusLevel ? LevelPath::Warp : LevelPath::WarpReturn;
    else if (rs == 1) path = LevelPath::Respawn;
    else if (es == 1) path = LevelPath::LifeLost;
    else if (es == 0xFF) path = LevelPath::Ending;
    if (path == LevelPath::None) {
        f.level_state_ax = 1;   // loc_4C99: AX = 1, CF = 0
        return false;
    }

    FlowEvent e;
    e.kind = FlowEventKind::SequenceBegin;
    e.sequence = mode != 0 ? SequenceKind::Exit : SequenceKind::Bounce;
    e.path = path;
    hooks.fire(e);
    f.nested = mode != 0 ? NestedKind::Exit : NestedKind::Bounce;
    f.level_state_ran_sequence = true;

    if (mode == 0) {
        f.level_state_ax = 1;
        if (path == LevelPath::Respawn) {
            begin_death_bounce(g);
            f.level_state = LevelStatePhase::RespawnBounce;
        } else if (path == LevelPath::LifeLost) {
            // NextFreeSegment = LevelSegment: loader bookkeeping, no state.
            begin_death_bounce(g);
            f.level_state = LevelStatePhase::LifeLostBounce;
        } else {
            begin_show_ending_picture(g);
            f.level_state = LevelStatePhase::Ending;
        }
        return true;
    }

    if (mode >= 2) {
        const u8 lvl = s.game.current_level;
        if (lvl < kFirstBonusLevel) {
            // loc_4C8F: the warp table, no exit sequence.
            const u8 dest = tables::kWarpLevelTable[lvl];
            if (dest >= kLevelCount) unreachable_quirk("UpdateLevelState: warp from a level without a WarpLevelTable destination");
            s.game.current_level = dest;
            begin_staggered_blocks(g);
            f.level_state = LevelStatePhase::ClearThenFinish;
            return true;
        }
        // quirk (unresolved.md R11): the unbounded equality scan of WarpLevelTable; its result is
        // the scan distance (tables::kWarpReverseScan). From 0Dh and 0Fh the scan ends outside
        // the table (2Fh, 94h): no warp exists on those levels.
        const u8 back = tables::kWarpReverseScan[static_cast<std::size_t>(lvl - kFirstBonusLevel)];
        if (back >= kFirstBonusLevel) unreachable_quirk("UpdateLevelState: warp return scan past WarpLevelTable (R11)");
        s.game.current_level = back;
    }
    // loc_4CBA: mode 1, or a warp id just mapped back.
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
            s.game.current_level = static_cast<u8>(s.game.current_level + 1);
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
            // RespawnPath: the bounce, then the game over in a demo or on EndSignal, else the
            // checkpoint restart.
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

// ---- PlayDeathBounce -----------------------------------------------------------------------------

// PlayDeathBounce (MODULE3, level.c) head: sound 7 at the player, PlayerHurtTimer 0, PlayerFrameWord
// 21h, PlayerVelY 0Fh, PlayerVelX +5 / -5 away from the view centre.
void begin_death_bounce(Sim& g) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    start_sound_effect(g, kSoundDeathBounce, AudioSource{AudioSourceKind::Player, false, s16(p.x), s16(p.y)});
    p.blink = 0;
    set_slot_frame(g, kSlotPlayer, 0x21);
    p.vel_y = 0x0F;
    // c/level.c PlayDeathBounce: the view centre, half the view's width from the camera.
    const u16 limit = static_cast<u16>((s.camera.camera_col << 4) + s.view.geo.width_px / 2);
    p.vel_x = p.x < limit ? u16{5} : u16{0xFFFB};
    s.flow.bounce = BouncePhase::Frame;
    s.flow.bounce_frames = 0;
}

// 3Ch frames, each paced by PresentFrame (Frame, timing.md 7: 2.472 s), then ClearStaggeredBlocks.
Pace step_death_bounce(Sim& g, const FlowHooks& hooks) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    PlayerSlot& p = s.slots.player;
    for (;;) {
        switch (f.bounce) {
        case BouncePhase::Start:
            begin_death_bounce(g);
            break;
        case BouncePhase::Frame:
            set_slot_frame(g, kSlotAttack, kSlotFree);   // PlayerSprite = FFFFh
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
            p.x = static_cast<u16>(p.x + p.vel_x);
            i16 vy = static_cast<i16>(s16(p.vel_y) - 1);
            if (vy < -16) vy = -16;
            p.vel_y = static_cast<u16>(vy);
            p.y = static_cast<u16>(p.y - static_cast<u16>(vy));
            f.bounce_frames = static_cast<u8>(f.bounce_frames + 1);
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

// ---- GameOverPath --------------------------------------------------------------------------------

void begin_game_over_path(Sim& g) { g.st.flow.game_over = GameOverPhase::Start; }

namespace {
// The observation point of RunGameOverScreen's entry (FlowEventKind::SequenceBegin).
void fire_game_over_screen(const FlowHooks& hooks) {
    FlowEvent e;
    e.kind = FlowEventKind::SequenceBegin;
    e.sequence = SequenceKind::GameOver;
    hooks.fire(e);
}
}  // namespace

// GameOverPath (level.c): TryShowIntroKeyed (CF not tested), resource slot 11h, RunGameOverScreen,
// then PlayerFrameWord 0Dh, CurrentLevel 0, score 0, ExtraLifeBlocks 0 and ResetItemTally with
// ES = DATA (RunGameOverScreen leaves ES = DATA: the whole tally is cleared).
Pace step_game_over_path(Sim& g, const FlowHooks& hooks) {
    PlayFlowState& f = g.st.flow;
    for (;;) {
        switch (f.game_over) {
        case GameOverPhase::Start:
            // c/level.c GameOverPath: the widescreen simulation's authored 320 stage first.
            view_stage(g);
            if (begin_try_show_intro_keyed(g)) {
                f.game_over = GameOverPhase::IntroKeyed;
                break;
            }
            activate_resource_slot(g, kGameOverMusicSlot);
            f.nested = NestedKind::GameOver;
            fire_game_over_screen(hooks);
            begin_run_game_over_screen(g);
            f.game_over = GameOverPhase::Screen;
            break;
        case GameOverPhase::IntroKeyed: {
            const Pace p = step_try_show_intro_keyed(g);
            if (p != Pace::Done) return p;
            activate_resource_slot(g, kGameOverMusicSlot);
            f.nested = NestedKind::GameOver;
            fire_game_over_screen(hooks);
            begin_run_game_over_screen(g);
            f.game_over = GameOverPhase::Screen;
            break;
        }
        case GameOverPhase::Screen: {
            const Pace p = step_run_game_over_screen(g);
            if (p == Pace::Frame) {
                // RunGameOverScreen's frame wait follows its sprite pass (its PresentFrame): the
                // observer's nested-frame point.
                FlowEvent e;
                e.kind = FlowEventKind::NestedFrameEnd;
                e.sequence = SequenceKind::GameOver;
                hooks.fire(e);
            }
            if (p != Pace::Done) return p;
            set_slot_frame(g, kSlotPlayer, 0x000D);
            game_over_path_reset(g.st);
            f.game_over = GameOverPhase::Start;
            return Pace::Done;
        }
        }
    }
}

}  // namespace pre2::play
