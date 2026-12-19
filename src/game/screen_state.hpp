// FrontendState: state of the screens outside gameplay: startup credits, TITUS,
// PRESENT, menu, MODE / ENTER CODE, attract intro scene, world map, CASTLE, game over, ending,
// intro pictures. STATE_MAP.md rows "FrontendState" list the original labels that live here.
//
// Two kinds of fields:
//   - the original's variables (ExpertFlag, the map-screen block, the fade bytes FadeEntryCount /
//     FadeEntryIndex), under their own names, with the image values;
//   - the state machines of runtime/screens.hpp: each blocking routine has a struct with its
//     phase and the locals that live across a wait. A child routine has its own struct, so a
//     parent and its child never share a phase field. The machines are strictly nested (the
//     original program runs one routine chain at a time), so one struct per routine suffices.
// Presentation: `display` is the ScreenScene the screens last built (what VRAM shows, in
// ScreenScene terms) and `ring` the scroll ring of the map screens, so every step can publish the
// picture from GameState alone (runtime/screens.hpp: each step publishes g.out.scene).
#pragma once

#include <array>

#include "assets/types.hpp"
#include "core/int.hpp"
#include "game/scene_screens.hpp"

namespace pre2 {

// FrameCallback: the per-frame routine of RunCallbackMapScreen (the original stores
// the CS offset of UpdateModeSelectFrame / UpdateCodeEntryFrame).
enum class MapScreenCallback : u8 { ModeSelect, CodeEntry };

// The machines' phases (runtime/screens_*.cpp; Idle: not running, or done).
enum class FadePhase : u8 { Idle = 0, Running = 1 };
enum class ButtonWaitPhase : u8 { FirstTurn = 0, WaitPress, WaitRelease, Done };
enum class PictureFadeInPhase : u8 {
    Idle = 0,
    ModeSet,     // the mode set is on screen; wait a retrace
    Shown,       // the palette black, the picture drawn; wait a retrace
    StartFade,
    FadeIn,
};
enum class PlanarPicturePhase : u8 { Idle = 0, ModeSet, Show, FadeIn };
enum class TitusPhase : u8 { Idle = 0, FadeIn, Hold, FadeOut };
enum class PresentPhase : u8 { Idle = 0, FadeIn, Morph };
enum class MapScreenPhase : u8 {
    Idle = 0,
    ShowFrame,    // set the display start, wait for the retrace
    NextFrame,    // the frame's callback and the background repair
    FadeOut,
};
enum class WorldMapPhase : u8 {
    Idle = 0,
    ScrollShow,    // set the display start, wait for the retrace
    ScrollStep,    // one pixel of scroll, a new map column every 8
    HoldShow,
    HoldStep,
    FadeOut,
};
enum class AttractScenePhase : u8 { Idle = 0, RunRight, RunRightPresent, RunLeft, RunLeftPresent };
enum class GameOverScreenPhase : u8 { Idle = 0, Frame, FrameWait, Retrace, FadeOut };
enum class FrontEndPhase : u8 {
    Idle = 0,
    Top,            // the restart point (also after a cancelled ENTER CODE)
    MenuPicture,    // the MENU picture fades in
    MenuWait,       // the menu waits for a key or the idle timeout
    ModeScreen,
    CodeScreen,
    StartFade,      // a game starts: fade out
    AttractFade,    // the idle timeout: fade out before MENU2
    AttractPicture,
    AttractScene,
    DemoFade,
    DemoFinalFade,
};
enum class TextPagePhase : u8 { Idle = 0, Wait };
enum class PictureWaitPhase : u8 { Idle = 0, FadeIn, Button, FadeOut, Intro };
enum class IntroPicturePhase : u8 { Idle = 0, Wait };

// FadeOutPaletteToBlack (MODULE3).
struct FadeOutMachine {
    FadePhase phase = FadePhase::Idle;
    u16 lit_in_pass = 0;        // OR of (red << 8) | result over the pass: 0 = all black
    bool waited = false;        // the retrace wait of the current 32-entry group is over
    u16 pass = 0;               // completed passes (presentation)
};

// fade_in_passes, of ShowMode13PictureFadeIn and ShowPlanarPicture.
struct FadeInMachine {
    FadePhase phase = FadePhase::Idle;
    std::array<assets::Rgb6, 256> target{};   // the palette at pal:0 (entries past the file's: 0)
    u8 last_green = 0;          // the green and blue of the last entry read (before its step)
    u8 last_blue = 0;
    u16 moved_in_pass = 0;      // components moved in the pass
    bool waited = false;
    u16 pass = 0;
};

// WaitForButtonPressRelease (system.c).
struct ButtonWaitMachine {
    ButtonWaitPhase phase = ButtonWaitPhase::FirstTurn;
};

// ShowMode13PictureFadeIn (MODULE3).
struct Mode13PictureMachine {
    PictureFadeInPhase phase = PictureFadeInPhase::Idle;
    ScreenPicture picture = ScreenPicture::None;
    u8 fade_last_green = 0;     // the last green the fade read: the PRESENT morph's first count
};

// ShowPlanarPicture (MENU2).
struct PlanarPictureMachine {
    PlanarPicturePhase phase = PlanarPicturePhase::Idle;
};

// ShowTitusScreen.
struct TitusMachine {
    TitusPhase phase = TitusPhase::Idle;
    u8 hold = 0;                // retraces waited of the 46h hold
};

// ShowPresentTitle: the morph works on the DAC itself (the work buffer equals the DAC at every
// point: it is read from the DAC and every component written to both), so only the loop
// counters live here.
struct PresentMachine {
    PresentPhase phase = PresentPhase::Idle;
    u16 k = 0;                  // component 0..2FFh of the pass
    u8 writes_since_retrace = 0;   // the 82-write retrace counter (continuous across passes)
    u16 snapped_in_pass = 0;    // components snapped in the pass
    u16 pass = 0;
};

// RunCallbackMapScreen.
struct MapScreenMachine {
    MapScreenPhase phase = MapScreenPhase::Idle;
};

// ShowWorldMapScrollIn.
struct WorldMapMachine {
    WorldMapPhase phase = WorldMapPhase::Idle;
    u8 hold = 0;                // retraces left in the hold (from 46h down)
    i16 marker_x = 0;           // the stamped marker's top-left in map pixels ((x >> 3) * 8,
    i16 marker_y = 0;           // (y - 20h) & FFh)
    u8 marker_level = 0;        // CurrentLevel at the stamp
};

// RunLevelIntroScene.
struct IntroSceneMachine {
    AttractScenePhase phase = AttractScenePhase::Idle;
    u16 run_frames = 0;         // frames of the run to the right
};

// RunGameOverScreen.
struct GameOverMachine {
    GameOverScreenPhase phase = GameOverScreenPhase::Idle;
};

// RunFrontEnd.
struct FrontEndMachine {
    FrontEndPhase phase = FrontEndPhase::Idle;
};

// The text screens and the picture sequences with one phase each.
struct TextPageMachine {
    TextPagePhase phase = TextPagePhase::Idle;
};
struct PictureWaitMachine {
    PictureWaitPhase phase = PictureWaitPhase::Idle;
};
struct IntroPictureMachine {
    IntroPicturePhase phase = IntroPicturePhase::Idle;
};

struct FrontendState {
    // ---- original variables ----------------------------------------------------------------
    u8 expert_flag = 0;                 // ExpertFlag, image 0, persists between visits
    u16 prev_map_scroll_x = 0;          // PrevMapScrollX
    u16 prev_map_scroll_y = 0;          // PrevMapScrollY
    u16 map_scroll_x = 0;               // MapScrollX
    u16 map_scroll_y = 0;               // MapScrollY
    u16 screen_start_offset = 0;        // ScreenStartOffset: CRTC start in the ring
    u16 prev_screen_start_offset = 0;   // PrevScreenStartOffset
    u8 wave_phase = 0;                  // WavePhase
    u16 text_cursor_offset = 0;         // TextCursorOffset
    u16 code_input_count = 0;           // CodeInputCount
    u8 code_entry_state = 0;            // CodeEntryState: 0 input, 1 wrong, 2 done
    u8 text_advance = 0;                // TextAdvance
    u16 text_font_bank = 0;             // TextFontBank: (old MapScrollX & 7) * 0x1080
    MapScreenCallback frame_callback = MapScreenCallback::ModeSelect;   // FrameCallback
    u16 code_error_timer = 0;           // CodeErrorTimer
    u8 screen_exit_requested = 0;       // ScreenExitRequested
    // CodeHistory0..2, CodeValue: beyond the program file, never initialised by
    // the original; the reference load leaves zero (passwords.md 5).
    u16 code_history0 = 0;
    u16 code_history1 = 0;
    u16 code_history2 = 0;
    u16 code_value = 0;
    u8 screen_first_frame = 0;          // ScreenFirstFrame
    std::array<u8, 4> code_box{{'[', '[', '[', '['}};   // the ENTER CODE boxes
    u8 fade_entry_count = 0;            // FadeEntryCount, image 0
    u8 fade_entry_index = 0;            // FadeEntryIndex

    // ---- what the screens show (the display's blanking and pel pan: VideoState) ----------------
    // MODE / ENTER CODE: the MOTIF pixel that MapScrollX / MapScrollY put at the window's
    // top-left (bookkeeping for RingView::motif_x / motif_y; nothing reads it back).
    u16 motif_x = 0;
    u16 motif_y = 0;
    // The fade in progress, for Scene::transition (0 none, else TransitionKind values).
    u8 transition_kind = 0;
    u8 transition_phase = 0;
    u16 transition_step = 0;
    ScreenScene display;                // what the screens last put on screen (ring pointer unused)
    DisplayRingPixels ring{};           // the map screens' 8 KiB display ring, one byte per pixel

    // ---- machines --------------------------------------------------------------------------
    FadeOutMachine fade_out;
    FadeInMachine fade_in;
    ButtonWaitMachine button_wait;
    Mode13PictureMachine mode13;
    PlanarPictureMachine planar;
    TitusMachine titus;
    PresentMachine present;
    MapScreenMachine map_screen;
    WorldMapMachine world_map;
    IntroSceneMachine intro_scene;
    GameOverMachine game_over;
    FrontEndMachine front_end;
    TextPageMachine late_year_credits;
    TextPageMachine credits;
    IntroPictureMachine intro_body;     // ShowIntroBody (TryShowIntroKeyed, ShowIntroPicture)
    PictureWaitMachine ending;
    PictureWaitMachine castle;
};

}  // namespace pre2
