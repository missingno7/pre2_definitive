// The root of the program: the start-up (original: ProgramEntry), the level loop that goes
// through the front end, the world map or the CASTLE picture to the next level (LevelRestart,
// recon restart_to_level), the level start (LevelStart) and the gameplay frames (MainFrameLoop);
// recon c/game.c, with the game-visible effects of InitSoundDevices (c/startup.c).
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

constexpr u8 kMusicTitle = 3;                     // resource slot of PRESENTA.TRK
constexpr u8 kFirstBonusLevel = 10;
constexpr u8 kFirstCastleLevel = 8;               // levels 8 and 9 are expert only
constexpr std::size_t kInputLogSeedBytes = 2048;

// The demo shipped with the game (KEYB.SQZ): the input log (value and repeat count per entry,
// then the end word), the difficulty and the level, in its last two bytes.
void seed_input_log(Sim& g) {
    const std::vector<u8>& seed = g.game_assets().input_log_seed;
    if (seed.size() < kInputLogSeedBytes) unreachable_quirk("ProgramEntry: KEYB.SQZ shorter than 2048 bytes");
    InputLog& log = g.st.input_log;
    for (std::size_t i = 0; i < kInputLogEntries; ++i) log.entries[i] = InputLogEntry{seed[2 * i], seed[2 * i + 1]};
    log.demo_expert_flag = seed[kInputLogSeedBytes - 2];
    log.demo_start_level = seed[kInputLogSeedBytes - 1];
}

// GameConfig::skippable_intro: a fire key (the keyboard group of InputFire) is held. The title
// screens poll no input, so the held-key table is read as it is: nothing is recorded. The skip
// continues at a new game's LevelRestart, where the titles end anyway: fade to black, the title
// music, the menu.
bool intro_skip_requested(const Sim& g) {
    if (!g.cfg.skippable_intro) return false;
    const auto& keys = g.st.input.key_down_table;
    return (keys[key_index(Key::Enter)] | keys[key_index(Key::Space)] | keys[key_index(Key::Sc74)] | keys[key_index(Key::F11)]) != 0;
}

// Original: InitSoundDevices, in the reference configuration: with sound on, the Sound Blaster is
// found (SoundState bit 0) and the audio engine is initialised (the sample bank is the engine's:
// audio::EngineAssets). Without sound nothing the game reads changes.
void init_sound_devices(Sim& g) {
    if (!g.cfg.sound) return;
    g.st.audio.sound_state |= 1;
    // id 1: the music enabled (the original's /B switch not given).
    g.out.audio.push_back(AudioCommand{AudioCommandKind::DeviceInit, 1, AudioSource{}});
}

// The state the front end leaves for a live game started at the armed level and difficulty: its
// start (no demo, the log cursor and the replay counters 0), the menu fade's entry count, the
// menu wait's slow-tick count 0, and a game start (screens_frontend.cpp start_game): the log
// cleared for recording, the level and difficulty, the camera step table on CpuClass >= 3.
void apply_direct_start(Sim& g) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    s.input_log.demo_playback = 0;
    s.input_log.input_log_cursor = 0;
    s.input_log.demo_input_value = 0;
    s.input_log.demo_repeat_count = 0;
    s.clocks.slow_tick_count = 0;
    s.clocks.slow_tick_count_high = 0;
    // The menu picture's fade in: every later fade to black (world map, level exit) runs over
    // 160 entries, a retrace per 32.
    s.frontend.fade_entry_count = 160;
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

// Original: LevelStart, up to its first wait: the level's music, the video mode set (not for
// levels 10 and up), the level loaded, its palette, the level state and the render slots reset, then the view entered.
// quirk (unresolved.md M6, game.c fill_render_slots): the original's fill of the render slots
// before the load writes elsewhere through a stale segment, and the reset after the load
// overwrites the slots anyway: omitted.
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

// The start-up, then the level loop forever.
Pace step_program(Sim& g, const FlowHooks& hooks) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    for (;;) {
        switch (f.program) {
        case ProgramPhase::Entry:
            // The command-line switches, the clock year and the CPU class are configuration
            // (GameConfig); the joystick calibration finds none (game/input.cpp); the VGA is
            // always there, and its check sets the video mode.
            set_level_video_mode(g);
            seed_input_log(g);
            if (f.direct_start) {
                // Verification direct start: no start-up screens.
                init_sound_devices(g);
                f.restart_value = 1;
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
                f.restart_value = 1;
                f.program = ProgramPhase::Restart;
                break;
            }
            const Pace p = step_show_titus_screen(g);
            if (p != Pace::Done) return p;
            activate_resource_slot(g, kMusicTitle);
            begin_show_present_title(g);
            f.program = ProgramPhase::PresentTitle;
            break;
        }
        case ProgramPhase::PresentTitle: {
            if (intro_skip_requested(g)) {
                f.restart_value = 1;
                f.program = ProgramPhase::Restart;
                break;
            }
            const Pace p = step_show_present_title(g);
            if (p != Pace::Done) return p;
            // The original loads the sprites here (no game state) and enters the level loop
            // with a non-zero value: the front end.
            f.restart_value = 1;
            f.program = ProgramPhase::Restart;
            break;
        }
        case ProgramPhase::Restart:
            // Original: LevelRestart. A non-zero restart value goes through the front end.
            if (f.restart_value != 0) {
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
            activate_resource_slot(g, kMusicTitle);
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
            if (level >= kFirstCastleLevel && level < kFirstBonusLevel && s.game.expert_mode == 0) {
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
            f.restart_value = 1;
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
                f.program = ProgramPhase::Restart;   // the level loop, with the frame's restart value
                break;
            }
            play::begin_main_frame(g);   // the next gameplay frame at once
            break;
        }
        }
    }
}

}  // namespace pre2
