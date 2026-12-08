// RunFrontEnd (MODULE3 cs:8E45) and RunLevelIntroScene (cs:8F2D).
// Sources: pre2_recon c/screens.c (RunFrontEnd, front_end_loop, enter_code_tail,
// level_start_tail, loc_8EFD, loc_8F29, RunLevelIntroScene, StepSpriteAnimation,
// RestoreBackdropToDrawPage), src/MODULE3.ASM; frontend.md 3, timing.md 7 (menu: unpaced busy
// loop with the 10Eh slow-tick timeout; intro walk: F).
#include "core/keys.hpp"
#include "game/player.hpp"
#include "game/present.hpp"
#include "game/scene.hpp"
#include "game/sim.hpp"
#include "game/tables/entities.hpp"
#include "game/tables/player.hpp"
#include "runtime/play.hpp"
#include "runtime/screens.hpp"

namespace pre2 {

using namespace screens_detail;

// ---- RunLevelIntroScene -----------------------------------------------------------------------------

namespace {

constexpr unsigned kIntroSlot0 = 2;   // render slots 2..9 (RenderSlot2*)

// StepSpriteAnimation (cs:92CB area): one step of the render slot's child script (slots 2..9 in
// the intro): a negative word is a relative jump; frame = (word & 1FFFh) + 138h with the mirror
// bit from bit 7 of the facing byte (+9).
void step_sprite_animation(Sim& g, unsigned slot) {
    IntroSpriteBody& body = g.st.screens.intro[slot - kIntroSlot0];
    u16 idx = body.script.index;
    u16 ax = tables::kChildScripts[idx];
    if (ax & 0x8000) {
        idx = static_cast<u16>(idx + static_cast<i16>(ax) / 2);
        ax = tables::kChildScripts[idx];
    }
    const u16 frame = static_cast<u16>((ax & 0x1FFF) + 0x138);
    const u8 dh = static_cast<u8>(lo8(body.facing) & 0x80);
    set_slot_frame(g, slot, with_hi8(frame, static_cast<u8>(hi8(frame) | dh)));
    body.script.index = static_cast<u16>(idx + 1);
}

// RestoreBackdropToDrawPage + DrawSpriteObjects + PresentFrame (FlipDisplayPage, then the frame
// wait: WaitSoundTicks, which the caller's next phase runs through play::wait_sound_ticks until it
// releases, recon c/screens.c walk_in_frame / loc_9002). The backdrop (MENU2, saved from page 0 at 3F40h) is copied over all 200 rows of the
// draw page; the sprite pass draws into rows 0..175. quirk: RestoreBackdropToDrawPage leaves DS
// = A000h, so PresentFrame's FrameKeptPace compare reads video memory (loads the latches); its
// branches are identical, so nothing visible follows.
Pace present_intro_frame(Sim& g) {
    draw_sprite_objects(g);
    flip_display_page(g);
    g.st.per_life.frame_kept_pace = 0;                     // WaitSoundTicks' first instruction
    FrontendState& f = g.st.frontend;
    f.display = ScreenScene{};
    f.display.kind = ScreenKind::IntroScene;
    f.display.picture = ScreenPicture::Menu2;
    f.transition_kind = 0;
    publish_screen(g);
    return Pace::Frame;
}

}  // namespace

namespace screens_detail {

void begin_run_level_intro_scene(Sim& g) {
    GameState& s = g.st;
    // Backdrop save: VRAM 0..1F3Fh of each plane (page 0 = the MENU2 picture ShowPlanarPicture
    // drew) to 3F40h: the IntroScene display restores it every frame.
    s.per_life.fade_out_active = 0;
    s.per_life.fade_in_active = 1;
    s.per_life.palette_fade_step = 0;
    s.per_life.fine_scroll = 0;
    s.camera.camera_col = 0;
    s.view.modern.fine_x = 0;
    s.camera.camera_row = 0;
    s.slots.player.x = 0;
    s.slots.player.y = 0xA9;
    s.slots.player.facing = 0;
    s.slots.player.vel_x = 0;
    s.slots.player.anim_ptr = tables::kPlayerAnimWalkOut;
    SlotHeader& chaser = s.slots.header(kIntroSlot0);
    bump_slot_generation(g, kIntroSlot0);                  // the record becomes the chaser
    chaser.x = 0x30;
    chaser.y = 0xA9;
    s.screens.intro[0].facing = 0;
    s.screens.intro[0].owner = 0;
    s.screens.intro[0].script = tables::kIntroSceneChildScript;
    s.per_life.player_alt_mode_flag = 0;
    s.frontend.intro_scene.bp = 0;
    s.frontend.intro_scene.phase = 1;
}

Pace step_run_level_intro_scene(Sim& g) {
    GameState& s = g.st;
    IntroSceneMachine& m = s.frontend.intro_scene;
    for (;;) {
        switch (m.phase) {
        case 1:
            // loc_8F96: one walk-in frame.
            m.bp = static_cast<u16>(m.bp + 1);
            advance_player_anim(g);
            step_sprite_animation(g, kIntroSlot0);
            m.phase = 2;
            return present_intro_frame(g);
        case 2: {
            if (play::wait_sound_ticks(g) == Pace::Frame) return Pace::Frame;
            s.slots.player.x = static_cast<u16>(s.slots.player.x + 5);
            const u16 ax = (m.bp & 3) == 0 ? 4 : 5;
            SlotHeader& chaser = s.slots.header(kIntroSlot0);
            chaser.x = static_cast<u16>(chaser.x + ax);
            // Repeats while DrawSpriteObjects drew the player (frame bit 2000h): until it leaves.
            if (s.slots.player.frame & kFrameDrawn) {
                m.phase = 1;
                break;
            }
            // Group set-up: the chaser turns; slot 2 (header and body) copied over slots 3..9
            // (overlapping forward movsw of 63 words: the same record repeated); slots 2..4 placed
            // behind the player.
            s.screens.intro[0].facing = 0xFFFF;
            s.screens.intro[0].hop_vel = 0;
            s.slots.player.facing = 0xFFFF;
            const SlotHeader head = s.slots.header(kIntroSlot0);
            for (unsigned k = 1; k < 8; ++k) {
                s.slots.header(kIntroSlot0 + k) = head;
                bump_slot_generation(g, kIntroSlot0 + k);  // a new walker in the slot
                s.screens.intro[k] = s.screens.intro[0];
            }
            u16 x = s.slots.player.x, y = s.slots.player.y;
            for (unsigned k = 0; k < 3; ++k) {
                x = static_cast<u16>(x + 0x1E);
                y = static_cast<u16>(y - 3);
                s.slots.header(kIntroSlot0 + k).x = x;
                s.slots.header(kIntroSlot0 + k).y = y;
            }
            m.phase = 3;
            break;
        }
        case 3:
            // loc_9002: one walk-off frame.
            advance_player_anim(g);
            for (unsigned k = 0; k < 3; ++k) {
                SlotHeader& h = s.slots.header(kIntroSlot0 + k);
                IntroSpriteBody& b = s.screens.intro[k];
                h.x = static_cast<u16>(h.x - 5);
                step_sprite_animation(g, kIntroSlot0 + k);
                if (h.y > 0xA9) b.hop_vel = static_cast<u16>(-b.hop_vel);
                b.hop_vel = static_cast<u16>(b.hop_vel + 8);
                h.y = static_cast<u16>(h.y + static_cast<u16>(static_cast<i16>(b.hop_vel) >> 4));
            }
            m.phase = 4;
            return present_intro_frame(g);
        case 4:
            if (play::wait_sound_ticks(g) == Pace::Frame) return Pace::Frame;
            s.slots.player.x = static_cast<u16>(s.slots.player.x - 7);
            if (static_cast<i16>(s.slots.player.x) >= 0) {
                m.phase = 3;
                break;
            }
            m.phase = 0;
            return Pace::Done;
        default: return Pace::Done;
        }
    }
}

}  // namespace screens_detail

// ---- RunFrontEnd ------------------------------------------------------------------------------------

namespace {

enum FrontEndPhase : u8 {
    kFeTop = 1,          // restart point (also of a cancelled ENTER CODE)
    kFeMenuPicture,      // ShowMode13PictureFadeIn(A0h), MENU
    kFeMenuWait,         // loc_8E7B
    kFeModeScreen,       // RunCallbackMapScreen(UpdateModeSelectFrame)
    kFeCodeScreen,       // RunCallbackMapScreen(UpdateCodeEntryFrame)
    kFeExitFade,         // loc_8EFD's fade
    kFeAttractFade,      // the fade before MENU2
    kFeAttractPicture,   // ShowPlanarPicture(MENU2)
    kFeIntroScene,       // RunLevelIntroScene
    kFeIntroFade,        // level_start_tail's fade
    kFeFinalFade,        // loc_8F29
};

bool key_down(const Sim& g, Key k) { return g.st.input.key_down_table[key_index(k)] != 0; }

// loc_8EFD: the live-game exit tail up to its fade: the 55AAh fill of the input log, the level and
// expert flag of the game, VScrollDirtyStepPtr on CpuClass >= 3.
void exit_tail(Sim& g) {
    GameState& s = g.st;
    fill_input_log_marker(s);
    s.input_log.demo_start_level = s.game.current_level;
    s.game.expert_mode = s.frontend.expert_flag;
    s.input_log.demo_expert_flag = s.frontend.expert_flag;
    if (g.cfg.cpu_class >= 3) s.session.vscroll_dirty_step_ptr = VScrollStepRef{VScrollStepRef::kFine};
    begin_fade_out_palette_to_black(g);
}

}  // namespace

void begin_run_front_end(Sim& g) { g.st.frontend.front_end.phase = kFeTop; }

Pace step_run_front_end(Sim& g) {
    GameState& s = g.st;
    FrontEndMachine& m = s.frontend.front_end;
    for (;;) {
        switch (m.phase) {
        case kFeTop:
            s.input_log.demo_playback = 0;
            s.input_log.input_log_cursor = 0;
            s.input_log.demo_input_value = 0;
            s.input_log.demo_repeat_count = 0;
            // PageInResource(8): MENU.SQZ into LevelSegment.
            begin_show_mode13_picture_fade_in(g, 0xA0, ScreenPicture::Menu, 0);
            m.phase = kFeMenuPicture;
            break;
        case kFeMenuPicture: {
            const Pace p = step_show_mode13_picture_fade_in(g);
            if (p != Pace::Done) return p;
            s.clocks.slow_tick_count = 0;
            s.clocks.slow_tick_count_high = 0;
            m.phase = kFeMenuWait;
            break;
        }
        case kFeMenuWait:
            // loc_8E7B: key levels (no PollInputState), then the timeout; one turn per pass.
            if (key_down(g, Key::N1)) {
                s.game.current_level = 0;
                level_video_mode(g);
                begin_run_callback_map_screen(g, MapScreenCallback::ModeSelect);
                m.phase = kFeModeScreen;
                break;
            }
            if (key_down(g, Key::N2)) {
                s.game.current_level = 0;
                level_video_mode(g);
                s.game.current_level = 0xFF;
                begin_run_callback_map_screen(g, MapScreenCallback::CodeEntry);
                m.phase = kFeCodeScreen;
                break;
            }
            if (key_down(g, Key::Space) || key_down(g, Key::Enter)) {
                s.game.current_level = 0;
                level_video_mode(g);
                begin_run_callback_map_screen(g, MapScreenCallback::ModeSelect);
                m.phase = kFeModeScreen;
                break;
            }
            if (s.clocks.slow_tick_count >= 0x10E) {
                begin_fade_out_palette_to_black(g);
                m.phase = kFeAttractFade;
                break;
            }
            return Pace::Turn;
        case kFeModeScreen: {
            const Pace p = step_run_callback_map_screen(g);
            if (p != Pace::Done) return p;
            s.game.current_level = 0;
            exit_tail(g);
            m.phase = kFeExitFade;
            break;
        }
        case kFeCodeScreen: {
            const Pace p = step_run_callback_map_screen(g);
            if (p != Pace::Done) return p;
            if (static_cast<i8>(s.game.current_level) < 0) {   // cancelled: RunFrontEnd again
                m.phase = kFeTop;
                break;
            }
            exit_tail(g);
            m.phase = kFeExitFade;
            break;
        }
        case kFeExitFade: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            m.phase = 0;
            return Pace::Done;
        }
        case kFeAttractFade: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            // PageInResource(0Ch): MENU2.SQZ.
            begin_show_planar_picture(g);
            m.phase = kFeAttractPicture;
            break;
        }
        case kFeAttractPicture: {
            const Pace p = step_show_planar_picture(g);
            if (p != Pace::Done) return p;
            begin_run_level_intro_scene(g);
            m.phase = kFeIntroScene;
            break;
        }
        case kFeIntroScene: {
            const Pace p = step_run_level_intro_scene(g);
            if (p != Pace::Done) return p;
            begin_fade_out_palette_to_black(g);
            m.phase = kFeIntroFade;
            break;
        }
        case kFeIntroFade: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            // The attract demo: DemoPlayback = 1, the level and expert flag of the log
            // (DATA[083Eh], DATA[083Dh]); VScrollDirtyStepPtr is not set on this path.
            s.input_log.demo_playback = 1;
            s.game.current_level = s.input_log.demo_start_level;
            s.game.expert_mode = s.input_log.demo_expert_flag;
            begin_fade_out_palette_to_black(g);   // loc_8F29
            m.phase = kFeFinalFade;
            break;
        }
        case kFeFinalFade: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            m.phase = 0;
            return Pace::Done;
        }
        default: return Pace::Done;
        }
    }
}

}  // namespace pre2
