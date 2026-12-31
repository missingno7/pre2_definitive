#pragma once

#include <array>
#include <cstddef>

#include "core/int.hpp"

namespace pre2 {

enum class ScrollScreen : u8 { WorldMap, ModeSelect, CodeEntry };

inline constexpr int kClassicScrollWidth = 312;
inline constexpr int kMotifPeriodX = 320;
inline constexpr int kMotifPeriodY = 199;

enum class MotifBottom : u8 { Repeat, OriginalRow, WaveCrest };

struct ScrollView {
    ScrollScreen screen = ScrollScreen::WorldMap;
    i32 x = 0;
    i32 y = 0;
    i16 marker_x = 0;
    i16 marker_y = 0;
    u16 marker_frame = 0;

    MotifBottom bottom = MotifBottom::Repeat;
    i16 crest_x = 0;               // phase of the displaced bottom row
    bool caption_visible = false;
    bool caption_expert = false;
    std::array<u8, 4> caption_boxes{};

    // The controls see the result of the key press before the next caption appears.
    std::array<u8, 4> code_box{};
    u8 code_state = 0;             // 0 typing, 1 wrong, 2 done

    bool operator==(const ScrollView&) const = default;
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
    Scroll,         // the world map and the MODE / ENTER CODE screens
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

    ScrollView scroll;
};

}  // namespace pre2
