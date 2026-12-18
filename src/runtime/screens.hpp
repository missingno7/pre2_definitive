// The fixed screens and the front end as explicit state machines.
//
// Convention for every blocking routine of the original (here and in the play flow):
//
//   begin_foo(g, args)   does what the routine does before its first wait and arms the machine
//                        (a `bool` begin returns false when the routine's gate fails and nothing
//                        was started: do not step it);
//   step_foo(g)          runs the routine up to its next wait and says how that wait is paced
//                        (runtime/pace.hpp). It returns Pace::Done when the original routine
//                        returns; the caller then continues at the same logical instant.
//
// A machine's phase and the locals that live across a wait are fields of its state struct in
// GameState (game/screen_state.hpp for the screens, game/flow_state.hpp for the play flow), so
// the whole program is resumable from GameState alone. A parent that calls a blocking child
// keeps a "in child" phase, forwards the child's Pace, and continues in the same step call when
// the child returns Done. Nothing here blocks, sleeps or reads a clock: waits on a counter read
// g.st.clocks (advanced by the timer-tick event), key waits read g.st.input (written by key
// events), and both pace their loop with Pace::Turn.
//
// Each step publishes what is on screen in g.out.scene (kind Screen: game/scene_screens.hpp).
#pragma once

#include "core/int.hpp"
#include "runtime/pace.hpp"

namespace pre2 {

struct Sim;

// The late-year page ("MY GAME IS STILL WORKING IN <year>", original: ShowLateYearCredits) when
// the clock year is 1996 or later; begin returns false before 1996.
bool begin_show_late_year_credits(Sim& g);
Pace step_show_late_year_credits(Sim& g);

// The TITUS picture: fade in, a second's hold, fade out (original: ShowTitusScreen).
void begin_show_titus_screen(Sim& g);
Pace step_show_titus_screen(Sim& g);

// The PRESENT title with its palette morph (original: ShowPresentTitle).
void begin_show_present_title(Sim& g);
Pace step_show_present_title(Sim& g);

// The front end (original: RunFrontEnd): the menu picture, the MODE / ENTER CODE screens, the
// attract path; ends with CurrentLevel, ExpertMode, DemoPlayback and the input log set for the
// game or the demo that follows.
void begin_run_front_end(Sim& g);
Pace step_run_front_end(Sim& g);

// The CASTLE picture the level loop shows instead of levels 8 and 9 in beginner mode, until a
// button press.
void begin_show_castle_picture(Sim& g);
Pace step_show_castle_picture(Sim& g);

// The world map between levels (original: ShowWorldMapScrollIn): the stage marker, the scroll,
// the hold, the fade.
void begin_show_world_map_scroll_in(Sim& g);
Pace step_show_world_map_scroll_in(Sim& g);

// The intro picture on the game over path when Ctrl + Alt + E are held alone (original:
// TryShowIntroKeyed); begin returns false otherwise.
bool begin_try_show_intro_keyed(Sim& g);
Pace step_try_show_intro_keyed(Sim& g);

// The game over screen (original: RunGameOverScreen). Done at once in a demo.
void begin_run_game_over_screen(Sim& g);
Pace step_run_game_over_screen(Sim& g);

// The ending (original: ShowEndingPicture, at the end of the final run): THEEND, a button wait,
// a fade out, the intro picture. After Done the level loop restarts with ending_restart_value.
void begin_show_ending_picture(Sim& g);
Pace step_show_ending_picture(Sim& g);
unsigned ending_restart_value(const Sim& g);

// The credits page when Ctrl + Alt + W are held alone during play (original: TryShowCredits),
// until a button press; begin returns false otherwise.
bool begin_try_show_credits(Sim& g);
Pace step_try_show_credits(Sim& g);

// The fade to black between screens and before the level loop's front end (original:
// FadeOutPaletteToBlack), a display retrace per 32 entries. Does nothing with fades disabled.
void begin_fade_out_palette_to_black(Sim& g);
Pace step_fade_out_palette_to_black(Sim& g);

// The wait for F4 or fire to be pressed and released (original: WaitForButtonPressRelease).
void begin_wait_for_button_press_release(Sim& g);
Pace step_wait_for_button_press_release(Sim& g);

// The intro picture after the ending (original: ShowIntroPicture) when the clock year is 1994 or
// later; begin returns false before. It shares one machine with the keyed intro picture.
bool begin_show_intro_picture(Sim& g);
Pace step_show_intro_picture(Sim& g);

// ---- shared by the screen implementation files (runtime/screens_*.cpp) -----------------------

namespace tables { struct Rgb6; }   // game/tables/refs.hpp
enum class ScreenPicture : u8;       // game/scene_screens.hpp
enum class MapScreenCallback : u8;   // game/screen_state.hpp
enum class Key : u8;                 // core/keys.hpp

namespace screens_detail {

// g.out.scene = the screen in FrontendState::display (kind Screen), with the palette, the video
// output state and the transition of the moment.
void publish_screen(Sim& g);
// A palette-only change (fades): the screen again when a screen is published, otherwise only
// Scene::palette of the scene in g.out (LevelRestart fades the last gameplay picture).
void publish_palette(Sim& g);

// Palette entries 0..15 from a 16-entry table, at once.
void set_dac_block_0_15(Sim& g, const tables::Rgb6* block);

// The video modes the screens set themselves (the BIOS mode numbers).
enum class VideoMode : u8 {
    HighRes16 = 0x12,    // 640x480, 16 colours: the intro picture
    Colours256 = 0x13,   // 320x200, 256 colours: the full-screen pictures
};
// A mode set: the mode's default palette, display memory cleared, video output on, pel pan 0.
void bios_mode_set(Sim& g, VideoMode mode);
// SetLevelVideoMode plus the screens' own view of it (display black, video on, pel pan 0).
void level_video_mode(Sim& g);

// Original: ShowMode13PictureFadeIn. The 256-colour mode, a black palette, the picture, then the
// palette fades in over its first `entry_count` entries (FadeEntryCount, which later fades reuse).
void begin_show_mode13_picture_fade_in(Sim& g, u8 entry_count, ScreenPicture picture);
Pace step_show_mode13_picture_fade_in(Sim& g);
// The green the fade in last read (the PRESENT morph starts its retrace counter from it).
u8 mode13_picture_last_green(const Sim& g);

// One component of the PRESENT title's palette morph: 2 steps toward the target, or a snap onto
// it from 1 away. Returns true for a snap (the morph ends after a pass without one).
bool step_morph_component(u8 target, u8& value);

// Original: ShowPlanarPicture, with the MENU2 picture (its only use).
void begin_show_planar_picture(Sim& g);
Pace step_show_planar_picture(Sim& g);

// Original: RunCallbackMapScreen, the MODE or the ENTER CODE screen.
void begin_run_callback_map_screen(Sim& g, MapScreenCallback callback);
Pace step_run_callback_map_screen(Sim& g);

// The secret key combination of the credits and the intro picture: Ctrl, Alt and `key` held and
// no other key (scan codes 01h..7Eh).
bool ctrl_alt_key_gate(const Sim& g, Key key);

// Original: RunLevelIntroScene, the attract scene after the MENU2 picture.
void begin_run_level_intro_scene(Sim& g);
Pace step_run_level_intro_scene(Sim& g);

}  // namespace screens_detail

}  // namespace pre2
