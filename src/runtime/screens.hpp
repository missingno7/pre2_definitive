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

// ShowLateYearCredits (MODULE2): the "still working" credits when ClockYear >= 1996.
// begin returns false when the year gate fails.
bool begin_show_late_year_credits(Sim& g);
Pace step_show_late_year_credits(Sim& g);

// ShowTitusScreen (MODULE3): the TITUS picture, fade in, hold, fade out.
void begin_show_titus_screen(Sim& g);
Pace step_show_titus_screen(Sim& g);

// ShowPresentTitle (MODULE3): the PRESENT title with its palette morph.
void begin_show_present_title(Sim& g);
Pace step_show_present_title(Sim& g);

// RunFrontEnd (MODULE3): the menu picture, MODE / ENTER CODE screens, the attract wait and the
// level-intro scene; ends with CurrentLevel, ExpertMode, DemoPlayback and the input log set for
// the game that follows.
void begin_run_front_end(Sim& g);
Pace step_run_front_end(Sim& g);

// The CASTLE picture of LevelRestart (levels 8..9 in beginner mode): ShowMode13PictureFadeIn
// (count FFh) then WaitForButtonPressRelease.
void begin_show_castle_picture(Sim& g);
Pace step_show_castle_picture(Sim& g);

// ShowWorldMapScrollIn (MODULE4): stage marker, scroll, hold, fade.
void begin_show_world_map_scroll_in(Sim& g);
Pace step_show_world_map_scroll_in(Sim& g);

// TryShowIntroKeyed (MODULE2), from the game-over path: the intro picture when the key gate
// passes. begin returns false when the gate fails (the original's CF = 1).
bool begin_try_show_intro_keyed(Sim& g);
Pace step_try_show_intro_keyed(Sim& g);

// RunGameOverScreen (MODULE4). Returns Done at once when DemoPlayback is set.
void begin_run_game_over_screen(Sim& g);
Pace step_run_game_over_screen(Sim& g);

// ShowEndingPicture (level.c, EndSignal = FFh): THEEND, button wait, fade out. After Done the
// play flow restarts with the AX the original returns (read with ending_restart_value).
void begin_show_ending_picture(Sim& g);
Pace step_show_ending_picture(Sim& g);
unsigned ending_restart_value(const Sim& g);

// TryShowCredits (MODULE2), from UpdatePlayer (W held alone): the in-game credits screen and its
// button wait. begin returns false when the key gate fails (CF = 1).
bool begin_try_show_credits(Sim& g);
Pace step_try_show_credits(Sim& g);

// FadeOutPaletteToBlack (MODULE3): the retrace-paced fade used between screens and by
// LevelRestart.
void begin_fade_out_palette_to_black(Sim& g);
Pace step_fade_out_palette_to_black(Sim& g);

// WaitForButtonPressRelease (system.c).
void begin_wait_for_button_press_release(Sim& g);
Pace step_wait_for_button_press_release(Sim& g);

// ShowIntroPicture (MODULE2), from ShowEndingPicture: the intro picture when ClockYear >= 1994.
// begin returns false when the year gate fails (CF = 1). TryShowIntroKeyed and this one share
// ShowIntroBody (one machine).
bool begin_show_intro_picture(Sim& g);
Pace step_show_intro_picture(Sim& g);

// ---- shared by the screen implementation files (runtime/screens_*.cpp) -----------------------

namespace tables { struct Rgb6; }   // game/tables/refs.hpp
enum class ScreenPicture : u8;       // game/scene_screens.hpp
enum class MapScreenCallback : u8;   // game/screen_state.hpp

namespace screens_detail {

// g.out.scene = the screen in FrontendState::display (kind Screen), with the DAC, the video
// gate and the transition of the moment.
void publish_screen(Sim& g);
// A palette-only change (fades): the screen again when a screen is published, otherwise only
// Scene::palette of the scene in g.out (LevelRestart fades the last gameplay picture).
void publish_palette(Sim& g);

// INT 10h AX=1012h, BX=0, CX=10h: DAC entries 0..15 from a 16-entry program table.
void set_dac_block_0_15(Sim& g, const tables::Rgb6* block);

// A BIOS mode set the screens make themselves (12h, 13h): the BIOS default DAC, display memory
// cleared, video output on, pel pan 0.
void bios_mode_set(Sim& g, u8 mode);
// SetLevelVideoMode plus the screens' own view of it (display black, video on, pel pan 0).
void level_video_mode(Sim& g);

// ShowMode13PictureFadeIn (MODULE3 cs:9190): FadeEntryCount = count, mode 13h, black DAC, the
// picture, video on, fade_in_passes toward the picture's palette. BX in and out.
void begin_show_mode13_picture_fade_in(Sim& g, u8 count, ScreenPicture picture, u16 bx);
Pace step_show_mode13_picture_fade_in(Sim& g);
u16 mode13_picture_result(const Sim& g);

// ShowPlanarPicture (MODULE3) with the MENU2 picture (its only use).
void begin_show_planar_picture(Sim& g);
Pace step_show_planar_picture(Sim& g);

// RunCallbackMapScreen (MODULE4 cs:96D5) with UpdateModeSelectFrame / UpdateCodeEntryFrame.
void begin_run_callback_map_screen(Sim& g, MapScreenCallback callback);
Pace step_run_callback_map_screen(Sim& g);

// The gate of TryShowCredits / TryShowIntroKeyed: Ctrl, Alt and the key `scan` held and no other
// scan code 01h..7Eh.
bool ctrl_alt_key_gate(const Sim& g, u8 scan);

// Writes render slot `slot`'s frame word; a change between FFFFh (hidden) and a frame gives the
// slot a new generation (game/present.hpp bump_slot_generation, identity rule (c)).
void set_slot_frame(Sim& g, unsigned slot, u16 frame);

// RunLevelIntroScene (MODULE3 cs:8F2D).
void begin_run_level_intro_scene(Sim& g);
Pace step_run_level_intro_scene(Sim& g);

}  // namespace screens_detail

}  // namespace pre2
