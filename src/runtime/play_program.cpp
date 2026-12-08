// The root of the play flow: ProgramEntry, the LevelRestart loop (restart_to_level), LevelStart and
// MainFrameLoop (recon c/game.c), with InitSoundDevices' game-visible effects (c/startup.c).
//
// File loads (KEYB.SQZ, ALLFONTS.SQZ, SAMPLE.SQZ, the level files, the pictures) take no logical
// time here: the decoded files are in SimAssets before the program starts, and what a load does to
// the game state is done by the routine that consumes it.
#include "core/keys.hpp"
#include "core/trap.hpp"
#include "game/input.hpp"
#include "game/level.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/sound.hpp"
#include "game/tables/level.hpp"
#include "runtime/play.hpp"
#include "runtime/screens.hpp"

namespace pre2 {

namespace {

constexpr u8 kTitleMusicSlot = 3;
constexpr u8 kFirstBonusLevel = 0x0A;
constexpr std::size_t kInputLogSeedBytes = 0x800;

// ProgramEntry: the 800h bytes of KEYB.SQZ to DATA:003Fh (the input log, the end word, then
// DemoExpertFlag at 083Dh and DemoStartLevel at 083Eh).
void seed_input_log(Sim& g) {
    const std::vector<u8>& seed = g.game_assets().input_log_seed;
    if (seed.size() < kInputLogSeedBytes) unreachable_quirk("ProgramEntry: KEYB.SQZ shorter than 800h bytes");
    InputLog& log = g.st.input_log;
    for (std::size_t i = 0; i < kInputLogEntries; ++i) log.entries[i] = InputLogEntry{seed[2 * i], seed[2 * i + 1]};
    log.demo_expert_flag = seed[0x7FE];
    log.demo_start_level = seed[0x7FF];
}

// GameConfig::skippable_intro: a fire key (the keyboard group of InputFire) is held. The title
// screens poll no input, so the held-key table is read as it is: nothing is recorded. The skip
// continues at LevelRestart(AX != 0), where the titles end anyway: fade to black, the title
// music, the menu.
bool intro_skip_requested(const Sim& g) {
    if (!g.cfg.skippable_intro) return false;
    const auto& keys = g.st.input.key_down_table;
    return (keys[key_index(Key::Enter)] | keys[key_index(Key::Space)] | keys[key_index(Key::Sc74)] | keys[key_index(Key::F11)]) != 0;
}

// InitSoundDevices (MODULE1, startup.c) in the reference configuration: with sound (no /M) the
// Sound Blaster is found; SbSetup sets SoundState bit 0 and the device is initialised (the sample
// bank is the engine's: audio::EngineAssets). The DMA / IRQ / DSP plumbing is not state (STATE_MAP).
// Without sound only PicMaskSaved is read: no state.
void init_sound_devices(Sim& g) {
    if (!g.cfg.sound) return;
    g.st.audio.sound_state = static_cast<u8>(g.st.audio.sound_state | 1);
    // id 1: OptionBits 40h (/B) clear, the music path enabled.
    g.out.audio.push_back(AudioCommand{AudioCommandKind::DeviceInit, 1, AudioSource{}});
}

// The state RunFrontEnd leaves for a live game started at the armed level / expert flag: its top
// (DemoPlayback, the log cursor and the replay counters 0), the menu fade's FadeEntryCount = A0h,
// the menu wait's SlowTickCount = 0 and the exit tail (screens_frontend.cpp exit_tail): the 55AAh log fill, DemoStartLevel, ExpertMode,
// DemoExpertFlag, VScrollDirtyStepPtr on CpuClass >= 3.
void apply_direct_start(Sim& g) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    s.input_log.demo_playback = 0;
    s.input_log.input_log_cursor = 0;
    s.input_log.demo_input_value = 0;
    s.input_log.demo_repeat_count = 0;
    s.clocks.slow_tick_count = 0;
    s.clocks.slow_tick_count_high = 0;
    // The menu picture's ShowMode13PictureFadeIn(0A0h): every later FadeOutPaletteToBlack (world
    // map, level exit) runs over 160 entries, one retrace per 32.
    s.frontend.fade_entry_count = 0xA0;
    s.game.current_level = f.direct_level;
    s.frontend.expert_flag = f.direct_expert;
    fill_input_log_marker(s);
    s.input_log.demo_start_level = s.game.current_level;
    s.game.expert_mode = s.frontend.expert_flag;
    s.input_log.demo_expert_flag = s.frontend.expert_flag;
    if (g.cfg.cpu_class >= 3) s.session.vscroll_dirty_step_ptr = VScrollStepRef{VScrollStepRef::kFine};
    f.direct_start = false;
}

}  // namespace

void arm_direct_start(GameState& s, u8 level, bool expert) {
    s.flow.direct_start = true;
    s.flow.direct_level = level;
    s.flow.direct_expert = expert ? u8{1} : u8{0};
}

namespace play {

// LevelStart (MODULE1, game.c) head: the level's music, SetLevelVideoMode below level 0Ah, LoadLevel,
// SetLevelPalette, ResetLevelState, ResetRenderSlots, then EnterLevelView.
// quirk (unresolved.md M6, game.c fill_render_slots): the rep stosw of FFFFh at ES:4F0Ah before
// LoadLevel goes through a stale ES and ResetRenderSlots overwrites RenderSlots afterwards: omitted.
void begin_level_start(Sim& g) {
    GameState& s = g.st;
    // c/game.c LevelStart: the widescreen simulation's request is latched here, once per level.
    begin_level_view(g);
    activate_resource_slot(g, tables::kLevelMusicSlot[s.game.current_level]);
    if (s.game.current_level < kFirstBonusLevel) set_level_video_mode(g);
    s.flow.level_start = LevelStartPhase::Head;
}

Pace step_level_start(Sim& g, const FlowHooks& hooks) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    for (;;) {
        switch (f.level_start) {
        case LevelStartPhase::Head: {
            FlowEvent e;
            e.kind = FlowEventKind::LevelStart;
            hooks.fire(e);
            if (s.game.current_level >= kLevelCount) unreachable_quirk("LevelStart: CurrentLevel beyond the 16 levels");
            load_level(g, s.game.current_level);
            set_level_palette(g);
            reset_level_state(g);
            reset_render_slots(g);
            begin_enter_view(g);
            f.level_start = LevelStartPhase::EnterView;
            break;
        }
        case LevelStartPhase::EnterView: {
            const Pace p = step_enter_view(g);
            if (p != Pace::Done) return p;
            draw_status_bar_background(g);
            copy_ring_window_to_page(g);
            present_frame_begin(g);
            f.level_start = LevelStartPhase::Present;
            break;
        }
        case LevelStartPhase::Present: {
            const Pace p = wait_sound_ticks(g);
            if (p != Pace::Now) return p;
            level_start_tail_reset(s);
            f.level_start = LevelStartPhase::Head;
            return Pace::Done;
        }
        }
    }
}

}  // namespace play

// ProgramEntry, then LevelRestart / MainFrameLoop forever.
Pace step_program(Sim& g, const FlowHooks& hooks) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    for (;;) {
        switch (f.program) {
        case ProgramPhase::Entry:
            // The switch scan, the vectors, ReadClockYear, ProbeCpuClass are configuration
            // (GameConfig); CheckVgaAdapter finds the VGA and runs SetLevelVideoMode.
            calibrate_joystick(g);
            set_level_video_mode(g);
            seed_input_log(g);
            if (f.direct_start) {
                // Verification direct start: no start-up screens.
                init_sound_devices(g);
                f.restart_ax = 1;
                f.program = ProgramPhase::Restart;
                break;
            }
            if (begin_show_late_year_credits(g)) {
                f.program = ProgramPhase::LateYearCredits;
                break;
            }
            init_sound_devices(g);
            begin_show_titus_screen(g);
            f.program = ProgramPhase::Titus;
            break;
        case ProgramPhase::LateYearCredits: {
            const Pace p = step_show_late_year_credits(g);
            if (p != Pace::Done) return p;
            if (g.cfg.late_year_wait_keeps_demo) {
                // GameConfig::late_year_wait_keeps_demo: the wait's recording is dropped.
                seed_input_log(g);
                s.input_log.input_log_cursor = 0;
            }
            init_sound_devices(g);
            begin_show_titus_screen(g);
            f.program = ProgramPhase::Titus;
            break;
        }
        case ProgramPhase::Titus: {
            if (intro_skip_requested(g)) {
                f.restart_ax = 1;
                f.program = ProgramPhase::Restart;
                break;
            }
            const Pace p = step_show_titus_screen(g);
            if (p != Pace::Done) return p;
            activate_resource_slot(g, kTitleMusicSlot);
            begin_show_present_title(g);
            f.program = ProgramPhase::PresentTitle;
            break;
        }
        case ProgramPhase::PresentTitle: {
            if (intro_skip_requested(g)) {
                f.restart_ax = 1;
                f.program = ProgramPhase::Restart;
                break;
            }
            const Pace p = step_show_present_title(g);
            if (p != Pace::Done) return p;
            // InitResourceMemory (resource cache placement), FRONT.SQZ and LoadSpriteSheet:
            // assets, no game state. LevelRestart with AX = DS:NextFreeSegment (nonzero).
            f.restart_ax = 1;
            f.program = ProgramPhase::Restart;
            break;
        }
        case ProgramPhase::Restart:
            // restart_to_level head.
            if (f.restart_ax != 0) {
                begin_fade_out_palette_to_black(g);
                f.program = ProgramPhase::FadeOut;
            } else {
                f.program = ProgramPhase::LevelCheck;
            }
            break;
        case ProgramPhase::FadeOut: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            set_level_video_mode(g);
            new_game_reset(s);
            activate_resource_slot(g, kTitleMusicSlot);
            if (f.direct_start) {
                apply_direct_start(g);
                FlowEvent e;
                e.kind = FlowEventKind::FrontEndExit;
                hooks.fire(e);
                f.program = ProgramPhase::LevelCheck;
                break;
            }
            {
                FlowEvent e;
                e.kind = FlowEventKind::FrontEndEntry;
                hooks.fire(e);
            }
            begin_run_front_end(g);
            f.program = ProgramPhase::FrontEnd;
            break;
        }
        case ProgramPhase::FrontEnd: {
            const Pace p = step_run_front_end(g);
            if (p != Pace::Done) return p;
            FlowEvent e;
            e.kind = FlowEventKind::FrontEndExit;
            hooks.fire(e);
            f.program = ProgramPhase::LevelCheck;
            break;
        }
        case ProgramPhase::LevelCheck: {
            const u8 level = s.game.current_level;
            if (level >= 8 && level < kFirstBonusLevel && s.game.expert_mode == 0) {
                begin_show_castle_picture(g);
                f.program = ProgramPhase::Castle;
                break;
            }
            if (level < kFirstBonusLevel) {
                set_level_video_mode(g);
                begin_show_world_map_scroll_in(g);
                f.program = ProgramPhase::WorldMap;
                break;
            }
            play::begin_level_start(g);
            f.program = ProgramPhase::LevelStart;
            break;
        }
        case ProgramPhase::Castle: {
            const Pace p = step_show_castle_picture(g);
            if (p != Pace::Done) return p;
            f.restart_ax = 1;
            f.program = ProgramPhase::Restart;
            break;
        }
        case ProgramPhase::WorldMap: {
            const Pace p = step_show_world_map_scroll_in(g);
            if (p != Pace::Done) return p;
            play::begin_level_start(g);
            f.program = ProgramPhase::LevelStart;
            break;
        }
        case ProgramPhase::LevelStart: {
            const Pace p = play::step_level_start(g, hooks);
            if (p != Pace::Done) return p;
            play::begin_main_frame(g);
            f.program = ProgramPhase::Play;
            break;
        }
        case ProgramPhase::Play: {
            const Pace p = play::step_main_frame(g, hooks);
            if (p != Pace::Done) return p;
            if (f.frame_restart) {
                f.frame_restart = false;
                f.program = ProgramPhase::Restart;   // LevelRestart with UpdateLevelState's AX
                break;
            }
            play::begin_main_frame(g);   // MainFrameLoop: the next MainFrameStep at once
            break;
        }
        }
    }
}

}  // namespace pre2
