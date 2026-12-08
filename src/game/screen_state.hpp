// FrontendState: state of the screens outside gameplay: startup credits, TITUS,
// PRESENT, menu, MODE / ENTER CODE, attract intro scene, world map, CASTLE, game over, ending,
// intro pictures. STATE_MAP.md rows "FrontendState" list the original labels that live here.
//
// Two kinds of fields:
//   - the original's variables (ExpertFlag, the map-screen block ds:B199..B1BB, the cs: fade
//     bytes FadeEntryCount / FadeEntryIndex), under their own names, with the image values;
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

// FrameCallback (ds:B1AE): the per-frame routine of RunCallbackMapScreen (the original stores
// the CS offset of UpdateModeSelectFrame / UpdateCodeEntryFrame).
enum class MapScreenCallback : u8 { ModeSelect, CodeEntry };

// FadeOutPaletteToBlack (cs:9286 area, MODULE3).
struct FadeOutMachine {
    u8 phase = 0;               // 0 idle / done, 1 running
    u16 bp = 0;                 // BP: OR of (red << 8) | result over the pass
    bool waited = false;        // the retrace wait of the current 32-entry group is over
    u16 pass = 0;               // completed passes (presentation)
};

// fade_in_passes (loc_91CF): ShowMode13PictureFadeIn and ShowPlanarPicture.
struct FadeInMachine {
    u8 phase = 0;               // 0 idle / done, 1 running
    std::array<assets::Rgb6, 256> target{};   // the palette at pal:0 (entries past the file's: 0)
    u8 bl = 0;                  // BX as left by the last entry read (green, blue)
    u8 bh = 0;
    u16 bp = 0;                 // components moved in the pass
    bool waited = false;
    u16 pass = 0;
};

// WaitForButtonPressRelease (system.c).
struct ButtonWaitMachine {
    u8 phase = 0;               // 0 first poll pending, 1 wait for press, 2 wait for release, 3 done
};

// ShowMode13PictureFadeIn (MODULE3 loc_9190 area).
struct Mode13PictureMachine {
    u8 phase = 0;
    ScreenPicture picture = ScreenPicture::None;
    u16 bx = 0;                 // BX in / out (the PRESENT morph starts its counter from BL)
};

// ShowPlanarPicture (MENU2).
struct PlanarPictureMachine {
    u8 phase = 0;
};

// ShowTitusScreen.
struct TitusMachine {
    u8 phase = 0;
    u8 hold = 0;                // retraces waited of the 46h hold
};

// ShowPresentTitle: the morph works on the DAC itself (the work buffer equals the DAC at every
// point: it is read from the DAC and every component written to both), so only the loop
// counters live here.
struct PresentMachine {
    u8 phase = 0;
    u16 k = 0;                  // component 0..2FFh of the pass
    u8 bl = 0;                  // the 82-write retrace counter (continuous across passes)
    u16 bp = 0;                 // components snapped in the pass
    u16 pass = 0;
};

// RunCallbackMapScreen (cs:96D5).
struct MapScreenMachine {
    u8 phase = 0;
};

// ShowWorldMapScrollIn (cs:9520).
struct WorldMapMachine {
    u8 phase = 0;
    u8 hold = 0;                // CX of the hold loop (46h down)
    i16 marker_x = 0;           // the stamped marker's top-left in map pixels ((x >> 3) * 8,
    i16 marker_y = 0;           // (y - 20h) & FFh)
    u8 marker_level = 0;        // CurrentLevel at the stamp
};

// RunLevelIntroScene (cs:8F2D).
struct IntroSceneMachine {
    u8 phase = 0;
    u16 bp = 0;                 // walk-in frame counter
};

// RunGameOverScreen (cs:9B23).
struct GameOverMachine {
    u8 phase = 0;
};

// RunFrontEnd (cs:8E45).
struct FrontEndMachine {
    u8 phase = 0;
};

// The text screens and the picture sequences with one phase each.
struct SequenceMachine {
    u8 phase = 0;
};

struct FrontendState {
    // ---- original variables ----------------------------------------------------------------
    u8 expert_flag = 0;                 // ExpertFlag (ds:B197), image 0, persists between visits
    u16 prev_map_scroll_x = 0;          // PrevMapScrollX (B199)
    u16 prev_map_scroll_y = 0;          // PrevMapScrollY (B19B)
    u16 map_scroll_x = 0;               // MapScrollX (B19D)
    u16 map_scroll_y = 0;               // MapScrollY (B19F)
    u16 screen_start_offset = 0;        // ScreenStartOffset (B1A1): CRTC start in the ring
    u16 prev_screen_start_offset = 0;   // PrevScreenStartOffset (B1A3)
    u8 wave_phase = 0;                  // WavePhase (B1A5)
    u16 text_cursor_offset = 0;         // TextCursorOffset (B1A6)
    u16 code_input_count = 0;           // CodeInputCount (B1A8)
    u8 code_entry_state = 0;            // CodeEntryState (B1AA): 0 input, 1 wrong, 2 done
    u8 text_advance = 0;                // TextAdvance (B1AB)
    u16 text_font_bank = 0;             // TextFontBank (B1AC): (old MapScrollX & 7) * 1080h
    MapScreenCallback frame_callback = MapScreenCallback::ModeSelect;   // FrameCallback (B1AE)
    u16 code_error_timer = 0;           // CodeErrorTimer (B1B0)
    u8 screen_exit_requested = 0;       // ScreenExitRequested (B1B2)
    // CodeHistory0..2, CodeValue (B1B3..B1BA): beyond the program file, never initialised by
    // the original; the reference load leaves zero (passwords.md 5).
    u16 code_history0 = 0;
    u16 code_history1 = 0;
    u16 code_history2 = 0;
    u16 code_value = 0;
    u8 screen_first_frame = 0;          // ScreenFirstFrame (B1BB)
    std::array<u8, 4> code_box{{'[', '[', '[', '['}};   // ds:B170, the ENTER CODE boxes
    u8 fade_entry_count = 0;            // FadeEntryCount (cs:9153), image 0
    u8 fade_entry_index = 0;            // FadeEntryIndex (cs:9154)

    // ---- the video state the screens program ---------------------------------------------------
    bool video_disabled = false;        // DisableVideoOutput in force (attribute PAS clear)
    u8 pel_pan = 0;                     // attribute register 13h as last written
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
    SequenceMachine late_year_credits;
    SequenceMachine credits;
    SequenceMachine intro_body;         // ShowIntroBody (TryShowIntroKeyed, ShowIntroPicture)
    SequenceMachine ending;
    SequenceMachine castle;
};

}  // namespace pre2
