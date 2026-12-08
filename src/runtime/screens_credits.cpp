// The text pages: ShowLateYearCredits and TryShowCredits / ShowCreditsScreen.
// Sources: pre2_recon c/credits.c (ShowLateYearCredits, ShowCreditsScreen, TryShowCredits),
// c/system.c (SetStartupPalette, PrintAsciiz, PrintDecimalWord, DrawFontChar); assets.md 8,
// frontend.md 1.
#include <string_view>

#include "core/keys.hpp"
#include "game/present.hpp"
#include "game/scene.hpp"
#include "game/sim.hpp"
#include "game/tables/palettes.hpp"
#include "game/tables/text.hpp"
#include "runtime/screens.hpp"

namespace pre2 {

using namespace screens_detail;

namespace {

// The value ProgramEntry writes over ALLFONTS bytes 3Dh..3Eh (assets.md 8.1): the segment of
// the ALLFONTS block, which is where KEYB.SQZ was loaded: NextFreeSegment = (B1BCh >> 4) +
// DATA + 1 with DATA = 1A0Fh in the reference load (the reconstruction's model of the shipped
// image loaded at PSP 1000h, c/game.c ProgramEntry). Machine-dependent in the original.
constexpr u16 kFontSegmentWord = 0x252B;

// TextByteColumn / TextRowOffset and the cells drawn: DrawFontChar's cursor. Platform values
// in the original (STATE_MAP: not state): they live only between the waits of one routine.
struct TextCursor {
    u16 column = 0;    // TextByteColumn
    u16 row = 0;       // TextRowOffset (bytes: 40 per scan line)
};

// DrawFontChar: the 8x12 cell at page offset TextRowOffset + TextByteColumn (DisplayPage is
// the page shown: cells are recorded page-relative), then TextByteColumn + 1.
void draw_font_char(Sim& g, TextCursor& c, u8 ch) {
    ScreenScene& d = g.st.frontend.display;
    const u16 at = static_cast<u16>(c.row + c.column);
    c.column = static_cast<u16>(c.column + 1);
    if (d.text_count >= kMaxScreenTextCells) return;   // the texts use at most 211 cells
    ScreenTextCell& cell = d.text[d.text_count++];
    cell.ch = ch;
    cell.x = static_cast<i16>((at % 40) * 8);
    cell.y = static_cast<i16>(at / 40);
}

void print_asciiz(Sim& g, TextCursor& c, std::string_view s) {
    for (char ch : s) draw_font_char(g, c, static_cast<u8>(ch));
}

// PrintDecimalWord: five positions, leading zeros as spaces except the last digit.
void print_decimal_word(Sim& g, TextCursor& c, u16 dx) {
    bool leading_done = false;   // DecimalLeadingZeroFlag
    u16 bx = 10000;
    do {
        u8 al = 0x30;
        while (dx >= bx) {
            dx = static_cast<u16>(dx - bx);
            ++al;
        }
        if (al == 0x30 && bx != 1 && !leading_done) al = 0x20;
        else leading_done = true;
        draw_font_char(g, c, al);
        bx = static_cast<u16>(bx / 10);
    } while (bx != 0);
}

// ClearDisplayPage + SetStartupPalette: the start of both text pages.
void start_text_page(Sim& g) {
    clear_display_page(g);
    set_dac_block_0_15(g, tables::kStartupDacTable.data());   // SetDacBlock0To15IfFlag: OptionVByte 5
    FrontendState& f = g.st.frontend;
    f.display = ScreenScene{};
    f.display.kind = ScreenKind::TextPage;
    f.display.font_segment_word = kFontSegmentWord;
    f.transition_kind = 0;
}

// The page after the closing ClearDisplayPage.
void clear_text_page(Sim& g) {
    clear_display_page(g);
    FrontendState& f = g.st.frontend;
    f.display = ScreenScene{};
    f.transition_kind = 0;
}

// ShowCreditsScreen (cs:24F8h).
void show_credits_screen(Sim& g) {
    const auto& t = tables::kCreditsText;
    start_text_page(g);
    TextCursor c{1, 0x0140};
    print_asciiz(g, c, t[0]);
    c.row = static_cast<u16>(c.row + 0x0230);
    c.column = 0x0E;
    print_asciiz(g, c, t[1]);
    c.row = static_cast<u16>(c.row + 0x0460);
    c.column = 4;
    print_asciiz(g, c, t[2]);
    c.row = static_cast<u16>(c.row + 0x0230);
    c.column = 0x0B;
    print_asciiz(g, c, t[3]);
    c.row = static_cast<u16>(c.row + 0x0460);
    c.column = 9;
    print_asciiz(g, c, t[4]);
    c.row = static_cast<u16>(c.row + 0x0230);
    c.column = 0x0B;
    print_asciiz(g, c, t[5]);
    c.column = 0x0F;
    c.row = 0x1770;
    print_asciiz(g, c, t[6]);
    c.column = 2;
    c.row = 0x1A40;
    print_asciiz(g, c, t[7]);
    c.row = static_cast<u16>(c.row + 0x01E0);
    c.column = 0;
    print_asciiz(g, c, t[8]);
}

}  // namespace

// ---- ShowLateYearCredits (cs:2409h) ---------------------------------------------------------------

bool begin_show_late_year_credits(Sim& g) {
    if (g.cfg.clock_year < 0x07CC) return false;   // before 1996
    const auto& t = tables::kLateYearCreditsText;
    start_text_page(g);
    TextCursor c{5, 0x0960};
    print_asciiz(g, c, t[0]);
    c.column = 0;
    c.row = static_cast<u16>(c.row + 0x01E0);
    print_asciiz(g, c, t[1]);
    print_decimal_word(g, c, g.cfg.clock_year);
    print_asciiz(g, c, t[2]);
    c.column = 1;
    c.row = 0x1680;
    print_asciiz(g, c, t[3]);
    c.column = 3;
    c.row = static_cast<u16>(c.row + 0x01E0);
    print_asciiz(g, c, t[4]);
    publish_screen(g);
    begin_wait_for_button_press_release(g);
    g.st.frontend.late_year_credits.phase = 1;
    return true;
}

Pace step_show_late_year_credits(Sim& g) {
    SequenceMachine& m = g.st.frontend.late_year_credits;
    if (m.phase != 1) return Pace::Done;
    const Pace p = step_wait_for_button_press_release(g);
    if (p != Pace::Done) return p;
    clear_text_page(g);
    publish_screen(g);
    m.phase = 0;
    return Pace::Done;
}

// ---- TryShowCredits (cs:2479h) ----------------------------------------------------------------------

bool begin_try_show_credits(Sim& g) {
    if (!ctrl_alt_key_gate(g, static_cast<u8>(Key::W))) return false;   // CF = 1
    show_credits_screen(g);
    publish_screen(g);
    begin_wait_for_button_press_release(g);
    g.st.frontend.credits.phase = 1;
    return true;
}

Pace step_try_show_credits(Sim& g) {
    SequenceMachine& m = g.st.frontend.credits;
    if (m.phase != 1) return Pace::Done;
    const Pace p = step_wait_for_button_press_release(g);
    if (p != Pace::Done) return p;
    clear_text_page(g);
    set_level_palette(g);
    publish_screen(g);
    m.phase = 0;
    return Pace::Done;
}

}  // namespace pre2
