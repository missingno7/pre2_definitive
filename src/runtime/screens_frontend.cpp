// The front end (original: RunFrontEnd): the menu picture and its keys, the MODE and ENTER CODE
// screens, and the attract path after an idle menu (the MENU2 picture, the attract scene, then the
// demo). Also the attract scene itself (original: RunLevelIntroScene).
// Sources: pre2_recon c/screens.c (RunFrontEnd, front_end_loop, enter_code_tail,
// level_start_tail, RunLevelIntroScene, StepSpriteAnimation, RestoreBackdropToDrawPage);
// frontend.md 3, timing.md 7 (menu: a busy loop with the slow-tick timeout; the attract scene:
// one gameplay frame per step).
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
using play::set_slot_frame;

// ---- the attract scene -------------------------------------------------------------------------------
//
// The hero runs right across the MENU2 picture with a creature at his heels; once he is off the
// screen he comes back running left, and three creatures hop away ahead of him.

namespace {

enum AttractScenePhase : u8 { kSceneIdle = 0, kSceneRunRight, kSceneRunRightPresent, kSceneRunLeft, kSceneRunLeftPresent };

constexpr unsigned kCreatureSlot0 = 2;     // render slots 2..9; the scene moves 2..4
constexpr unsigned kCreatureSlots = 8;
constexpr unsigned kHoppingCreatures = 3;
constexpr u16 kGroundY = 169;              // feet of the hero and the creatures
constexpr u16 kCreatureStartX = 48;
constexpr u16 kCreatureFrameBase = 0x138;  // the scene's sprite frames follow from here
constexpr u16 kHopGravity = 8;             // 1/16 pixel per frame, per frame

// Original: StepSpriteAnimation. One step of a creature's animation script: a negative word is a
// jump back (in bytes); otherwise the word is the frame, mirrored when the creature faces left.
void step_sprite_animation(Sim& g, unsigned slot) {
    IntroSpriteBody& body = g.st.screens.intro[slot - kCreatureSlot0];
    u16 position = body.script.index;
    u16 word = tables::kChildScripts[position];
    if (word & 0x8000) {
        position = static_cast<u16>(position + static_cast<i16>(word) / 2);
        word = tables::kChildScripts[position];
    }
    u16 frame = static_cast<u16>((word & kFrameNumberMask) + kCreatureFrameBase);
    if (body.facing & 0x80) frame |= kFrameMirror;
    set_slot_frame(g, slot, frame);
    body.script.index = static_cast<u16>(position + 1);
}

// One frame of the scene: the MENU2 picture restored over the whole draw page, the sprites over
// rows 0..175, the page flip, then the frame wait (the caller's next phase runs it through
// play::wait_sound_ticks until it releases).
// quirk: the original leaves its data segment pointing at video memory here, so the frame wait's
// first test reads video memory; both of its branches are identical, so nothing follows from it.
Pace present_attract_frame(Sim& g) {
    draw_sprite_objects(g);
    flip_display_page(g);
    g.st.per_life.frame_kept_pace = 0;   // the frame wait's first step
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
    // The MENU2 picture on screen is saved as the backdrop every frame restores.
    s.per_life.fade_out_active = 0;
    s.per_life.fade_in_active = 1;
    s.per_life.palette_fade_step = 0;
    s.per_life.fine_scroll = 0;
    s.camera.camera_col = 0;
    s.view.modern.fine_x = 0;
    s.camera.camera_row = 0;
    s.slots.player.x = 0;
    s.slots.player.y = kGroundY;
    s.slots.player.facing = 0;
    s.slots.player.vel_x = 0;
    s.slots.player.anim_ptr = tables::kPlayerAnimWalkOut;
    SlotHeader& creature = s.slots.header(kCreatureSlot0);
    bump_slot_generation(g, kCreatureSlot0);   // the slot now shows the creature
    creature.x = kCreatureStartX;
    creature.y = kGroundY;
    s.screens.intro[0].facing = 0;
    s.screens.intro[0].owner = 0;
    s.screens.intro[0].script = tables::kIntroSceneChildScript;
    s.per_life.player_alt_mode_flag = 0;
    s.frontend.intro_scene.bp = 0;   // frames of the run to the right
    s.frontend.intro_scene.phase = kSceneRunRight;
}

Pace step_run_level_intro_scene(Sim& g) {
    GameState& s = g.st;
    IntroSceneMachine& m = s.frontend.intro_scene;
    PlayerSlot& hero = s.slots.player;
    for (;;) {
        switch (m.phase) {
        case kSceneRunRight:
            ++m.bp;
            advance_player_anim(g);
            step_sprite_animation(g, kCreatureSlot0);
            m.phase = kSceneRunRightPresent;
            return present_attract_frame(g);
        case kSceneRunRightPresent: {
            if (play::wait_sound_ticks(g) == Pace::Frame) return Pace::Frame;
            hero.x = static_cast<u16>(hero.x + 5);
            SlotHeader& creature = s.slots.header(kCreatureSlot0);
            creature.x = static_cast<u16>(creature.x + (m.bp % 4 == 0 ? 4 : 5));   // falls behind a little
            // Until the hero is no longer drawn: off the right edge.
            if (hero.frame & kFrameDrawn) {
                m.phase = kSceneRunRight;
                break;
            }
            // The hero turns; the creature faces left too and is copied into slots 3..9 (the
            // original's overlapping forward copy repeats the one record); three of them start
            // ahead of the hero, each 30 pixels further and 3 higher.
            s.screens.intro[0].facing = 0xFFFF;
            s.screens.intro[0].hop_vel = 0;
            hero.facing = 0xFFFF;
            const SlotHeader first = s.slots.header(kCreatureSlot0);
            for (unsigned k = 1; k < kCreatureSlots; ++k) {
                s.slots.header(kCreatureSlot0 + k) = first;
                bump_slot_generation(g, kCreatureSlot0 + k);   // a new creature in the slot
                s.screens.intro[k] = s.screens.intro[0];
            }
            u16 x = hero.x, y = hero.y;
            for (unsigned k = 0; k < kHoppingCreatures; ++k) {
                x = static_cast<u16>(x + 30);
                y = static_cast<u16>(y - 3);
                s.slots.header(kCreatureSlot0 + k).x = x;
                s.slots.header(kCreatureSlot0 + k).y = y;
            }
            m.phase = kSceneRunLeft;
            break;
        }
        case kSceneRunLeft:
            advance_player_anim(g);
            for (unsigned k = 0; k < kHoppingCreatures; ++k) {
                SlotHeader& h = s.slots.header(kCreatureSlot0 + k);
                IntroSpriteBody& b = s.screens.intro[k];
                h.x = static_cast<u16>(h.x - 5);
                step_sprite_animation(g, kCreatureSlot0 + k);
                // A hop: below the ground the vertical speed turns over, gravity pulls.
                if (h.y > kGroundY) b.hop_vel = static_cast<u16>(-b.hop_vel);
                b.hop_vel = static_cast<u16>(b.hop_vel + kHopGravity);
                h.y = static_cast<u16>(h.y + (static_cast<i16>(b.hop_vel) >> 4));
            }
            m.phase = kSceneRunLeftPresent;
            return present_attract_frame(g);
        case kSceneRunLeftPresent:
            if (play::wait_sound_ticks(g) == Pace::Frame) return Pace::Frame;
            hero.x = static_cast<u16>(hero.x - 7);
            if (static_cast<i16>(hero.x) >= 0) {   // until the hero is off the left edge
                m.phase = kSceneRunLeft;
                break;
            }
            m.phase = kSceneIdle;
            return Pace::Done;
        default: return Pace::Done;
        }
    }
}

}  // namespace screens_detail

// ---- the front end -----------------------------------------------------------------------------------

namespace {

enum FrontEndPhase : u8 {
    kFrontEndIdle = 0,
    kFrontEndTop,            // the restart point (also after a cancelled ENTER CODE)
    kFrontEndMenuPicture,    // the MENU picture fades in
    kFrontEndMenuWait,       // the menu waits for a key or the idle timeout
    kFrontEndModeScreen,
    kFrontEndCodeScreen,
    kFrontEndStartFade,      // a game starts: fade out
    kFrontEndAttractFade,    // the idle timeout: fade out before MENU2
    kFrontEndAttractPicture,
    kFrontEndAttractScene,
    kFrontEndDemoFade,
    kFrontEndDemoFinalFade,
};

constexpr u8 kMenuFadeEntries = 160;
constexpr u16 kMenuIdleSlowTicks = 270;   // about 15 seconds
constexpr u8 kNoLevelChosen = 0xFF;       // ENTER CODE: still negative after a cancel

bool key_down(const Sim& g, Key k) { return g.st.input.key_down_table[key_index(k)] != 0; }

// A live game starts: the demo log is cleared for a new recording (the 0x55AA fill), the level and
// difficulty chosen become the game's and the log's; on the faster CPU classes the camera's fine
// vertical step table is selected. Then the fade out.
void start_game(Sim& g) {
    GameState& s = g.st;
    fill_input_log_marker(s);
    s.input_log.demo_start_level = s.game.current_level;
    s.game.expert_mode = s.frontend.expert_flag;
    s.input_log.demo_expert_flag = s.frontend.expert_flag;
    if (g.cfg.cpu_class >= 3) s.session.vscroll_dirty_step_ptr = VScrollStepRef{VScrollStepRef::kFine};
    begin_fade_out_palette_to_black(g);
}

void open_map_screen(Sim& g, MapScreenCallback screen) {
    level_video_mode(g);
    begin_run_callback_map_screen(g, screen);
}

}  // namespace

void begin_run_front_end(Sim& g) { g.st.frontend.front_end.phase = kFrontEndTop; }

Pace step_run_front_end(Sim& g) {
    GameState& s = g.st;
    FrontEndMachine& m = s.frontend.front_end;
    for (;;) {
        switch (m.phase) {
        case kFrontEndTop:
            s.input_log.demo_playback = 0;
            s.input_log.input_log_cursor = 0;
            s.input_log.demo_input_value = 0;
            s.input_log.demo_repeat_count = 0;
            begin_show_mode13_picture_fade_in(g, kMenuFadeEntries, ScreenPicture::Menu);
            m.phase = kFrontEndMenuPicture;
            break;
        case kFrontEndMenuPicture: {
            const Pace p = step_show_mode13_picture_fade_in(g);
            if (p != Pace::Done) return p;
            s.clocks.slow_tick_count = 0;
            s.clocks.slow_tick_count_high = 0;
            m.phase = kFrontEndMenuWait;
            break;
        }
        case kFrontEndMenuWait:
            // Keys are read as held (no input poll); one turn per pass.
            if (key_down(g, Key::N1)) {
                s.game.current_level = 0;
                open_map_screen(g, MapScreenCallback::ModeSelect);
                m.phase = kFrontEndModeScreen;
                break;
            }
            if (key_down(g, Key::N2)) {
                s.game.current_level = 0;
                level_video_mode(g);
                s.game.current_level = kNoLevelChosen;
                begin_run_callback_map_screen(g, MapScreenCallback::CodeEntry);
                m.phase = kFrontEndCodeScreen;
                break;
            }
            if (key_down(g, Key::Space) || key_down(g, Key::Enter)) {
                s.game.current_level = 0;
                open_map_screen(g, MapScreenCallback::ModeSelect);
                m.phase = kFrontEndModeScreen;
                break;
            }
            if (s.clocks.slow_tick_count >= kMenuIdleSlowTicks) {
                begin_fade_out_palette_to_black(g);
                m.phase = kFrontEndAttractFade;
                break;
            }
            return Pace::Turn;
        case kFrontEndModeScreen: {
            const Pace p = step_run_callback_map_screen(g);
            if (p != Pace::Done) return p;
            s.game.current_level = 0;
            start_game(g);
            m.phase = kFrontEndStartFade;
            break;
        }
        case kFrontEndCodeScreen: {
            const Pace p = step_run_callback_map_screen(g);
            if (p != Pace::Done) return p;
            if (static_cast<i8>(s.game.current_level) < 0) {   // cancelled: the front end again
                m.phase = kFrontEndTop;
                break;
            }
            start_game(g);
            m.phase = kFrontEndStartFade;
            break;
        }
        case kFrontEndStartFade: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            m.phase = kFrontEndIdle;
            return Pace::Done;
        }
        case kFrontEndAttractFade: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            begin_show_planar_picture(g);
            m.phase = kFrontEndAttractPicture;
            break;
        }
        case kFrontEndAttractPicture: {
            const Pace p = step_show_planar_picture(g);
            if (p != Pace::Done) return p;
            begin_run_level_intro_scene(g);
            m.phase = kFrontEndAttractScene;
            break;
        }
        case kFrontEndAttractScene: {
            const Pace p = step_run_level_intro_scene(g);
            if (p != Pace::Done) return p;
            begin_fade_out_palette_to_black(g);
            m.phase = kFrontEndDemoFade;
            break;
        }
        case kFrontEndDemoFade: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            // The demo: playback of the input log, at the level and difficulty it was recorded
            // with. Unlike a live start, the camera step table is left as it is.
            s.input_log.demo_playback = 1;
            s.game.current_level = s.input_log.demo_start_level;
            s.game.expert_mode = s.input_log.demo_expert_flag;
            begin_fade_out_palette_to_black(g);   // a second fade, over a black palette
            m.phase = kFrontEndDemoFinalFade;
            break;
        }
        case kFrontEndDemoFinalFade: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            m.phase = kFrontEndIdle;
            return Pace::Done;
        }
        default: return Pace::Done;
        }
    }
}

}  // namespace pre2
