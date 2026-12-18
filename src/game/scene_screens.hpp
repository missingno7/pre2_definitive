// ScreenScene: what a fixed screen or the front end shows (Scene::kind == SceneKind::Screen).
//
// Plain copyable data, filled by the screen machines (runtime/screens*.cpp) at the original's
// wait points and drawn by render/screens.cpp. It describes the picture in the original's own
// terms (which picture, which glyph cells, which window of the scroll ring) and never in VGA
// terms. Scene::palette is the DAC as the original holds it at the wait (every fade state is a
// palette state), Scene::blank the video-output gate, Scene::transition the fade or scroll in
// progress (PaletteFade: step = completed passes, phase Opening for a fade-in / morph, Closing
// for a fade-out; MapScroll: centre_x / centre_y = MapScrollX / MapScrollY).
//
// Output geometry. Every kind except IntroPicture is the original 320x200 picture (VGA modes
// 0Dh and 13h: displayed at 4:3, pixel aspect 5:6). IntroPicture is mode 12h: 640x480, square
// pixels (also 4:3).
//
// Sprites. IntroScene and GameOver draw the original sprite pass: the renderer takes it from
// Scene::game.sprites, the shown image record that FlipDisplayPage published (game/scene.hpp),
// clipped to the 320x176 sprite window. GameOver also shows Scene::game.hud in rows 176..199
// (the backdrop strip copy covers only rows 0..175 of the page, so the bottom rows keep what
// that page held).
#pragma once

#include <array>
#include <cstddef>
#include <memory>

#include "core/int.hpp"

namespace pre2 {

// ---- the scroll ring of the map screens -------------------------------------------------------
//
// ShowWorldMapScrollIn and RunCallbackMapScreen program the CRTC so that only the first 8 KiB
// of each plane are displayed, as a ring (address bit 13 is not used): the screens scroll by
// moving the start address through the ring and copy the edges into it. The ring is kept as
// 65536 pixels: ring byte address a (0..0x1FFF) holds pixels 8a..8a+7, left to right, each a
// colour 0..15 (the four plane bits). Rows are 40 bytes = 320 pixels; a 200-row window starting
// at byte s with pel pan p shows, at screen pixel (x, y), ring pixel (8s + 320y + p + x) mod
// 65536. Only `visible_width` = 312 columns are displayed (CRTC horizontal display end 26h);
// columns 312..319 show the overscan colour (DAC entry 0).
inline constexpr std::size_t kDisplayRingBytes = 0x2000;
inline constexpr std::size_t kDisplayRingPixels = kDisplayRingBytes * 8;
using DisplayRingPixels = std::array<u8, kDisplayRingPixels>;

enum class RingScreen : u8 {
    WorldMap,     // ShowWorldMapScrollIn
    ModeSelect,   // RunCallbackMapScreen with UpdateModeSelectFrame
    CodeEntry,    // RunCallbackMapScreen with UpdateCodeEntryFrame
};

// The periods of the MODE / ENTER CODE background (RunCallbackMapScreen's copies: a byte column
// 40 bytes back, a row 0x1F18 bytes = 199 rows on).
inline constexpr int kMotifPeriodX = 320;
inline constexpr int kMotifPeriodY = 199;

struct RingView {
    std::shared_ptr<const DisplayRingPixels> pixels;   // the ring as displayed (null: all colour 0)
    u16 start = 0;              // CRTC start address in bytes (0..0x1FFF)
    u8 pel = 0;                 // pel panning 0..7
    u16 visible_width = 312;
    // Semantic values of the frame (for presentations that redraw the screen their own way).
    RingScreen screen = RingScreen::WorldMap;
    i16 scroll_x = 0;           // MapScrollX: world map pixels 8..280h; MODE/CODE: -4 per frame
    i16 scroll_y = 0;           // MapScrollY (the wave, CpuClass != 0)
    u8 wave_phase = 0;          // WavePhase
    u8 expert_flag = 0;         // ExpertFlag (MODE: BEGINNER / EXPERT)
    std::array<u8, 4> code_box{};   // the four ENTER CODE characters ('[' = empty box)
    u8 code_state = 0;          // CodeEntryState: 0 input, 1 wrong code, 2 accepted / cancelled
    u8 marker_level = 0;        // world map: CurrentLevel of the stamped stage marker
    i16 marker_x = 0;           // world map: the stamp's top-left in map pixels
    i16 marker_y = 0;
    u16 marker_frame = 0;       // world map: the sprite frame stamped
    // MODE / ENTER CODE: the MOTIF pixel at the window's top-left. The scroll feeds what leaves
    // the window back in on the other side, so the background is MOTIF.SQZ repeated every
    // kMotifPeriodX columns and kMotifPeriodY rows.
    u16 motif_x = 0;
    u16 motif_y = 0;
};

// ---- glyph cells of the text pages ----------------------------------------------------------------

// One DrawFontChar cell: the character as printed (the renderer applies DrawFontChar's glyph
// arithmetic: g = c - 30h, 2 less again above 9, 8-bit; 48 bytes per glyph in ALLFONTS; 20h
// clears the cell) with the cell's top-left. A cell is 8x12 and every character overwrites all
// of it (all four planes), so cells are drawn in list order over a cleared page.
struct ScreenTextCell {
    u8 character = 0x20;
    i16 x = 0;
    i16 y = 0;
};
inline constexpr std::size_t kMaxScreenTextCells = 256;

// ---- the screen ---------------------------------------------------------------------------------

enum class ScreenKind : u8 {
    Black,          // a mode set or a cleared page with nothing on it
    Picture,        // a whole 320x200 picture (`picture`), PRESENT optionally with its logo strip
    TextPage,       // a cleared page with DrawFontChar cells (late-year credits, credits screen)
    Ring,           // the scroll ring of the world map and the MODE / ENTER CODE screens
    IntroScene,     // RunLevelIntroScene: MENU2 restored over all 200 rows + the sprite pass
    GameOver,       // RunGameOverScreen: the backdrop strip + the sprite pass + the page's HUD rows
    IntroPicture,   // ShowIntroBody: the 640x415 grey picture on a 640x480 black screen
};

enum class ScreenPicture : u8 {
    None,
    Titus,      // TITUS.SQZ (mode 13h)
    Present,    // PRESENT.SQZ (mode 13h)
    Menu,       // MENU.SQZ (mode 13h)
    Menu2,      // MENU2.SQZ (planar, 16 colours)
    Castle,     // CASTLE.SQZ (mode 13h)
    TheEnd,     // THEEND.SQZ (mode 13h)
    GameOver,   // GAMEOVER.SQZ (planar)
    Intro,      // LEVELH + LEVELI (planar, 640x415)
};

struct ScreenScene {
    ScreenKind kind = ScreenKind::Black;
    int width = 320;            // output size (see the geometry note above)
    int height = 200;

    // Picture, IntroScene (Menu2), GameOver (GameOver), IntroPicture (Intro).
    ScreenPicture picture = ScreenPicture::None;
    // Picture/Present: the 320x93 logo strip (PRESENT.SQZ) copied over rows 0..92.
    bool present_logo = false;

    // TextPage: the cells in print order; font_segment_word = the two bytes that replace
    // ALLFONTS bytes 3Dh..3Eh (assets.md 8.1: glyph '1', plane 1 rows 1..2).
    std::array<ScreenTextCell, kMaxScreenTextCells> text{};
    u16 text_count = 0;
    u16 font_segment_word = 0;

    // GameOver: FineScroll. Screen row r < 176 shows strip row s = fine_scroll + r: colour 0
    // for s < 200 (the cleared block), picture row s - 200 for 200 <= s < 400.
    u8 fine_scroll = 0;

    // Ring.
    RingView ring;
};

}  // namespace pre2
