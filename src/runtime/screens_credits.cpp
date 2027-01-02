// The two text pages: the late-year page ("MY GAME IS STILL WORKING IN <year>", shown at start-up
// from 1996 on) and the credits (Ctrl + Alt + W held alone during play).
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

// The word the original program writes into the font data at start-up (ALLFONTS bytes 3Dh..3Eh,
// assets.md 8.1): the memory segment the font was loaded at, 0x252B in the reference load (the
// reconstruction's model of the shipped program loaded at PSP 0x1000, c/game.c ProgramEntry). It
// shows in two glyphs of the text pages. Machine-dependent in the original.
constexpr u16 kFontSegmentWord = 0x252B;

constexpr u16 kTextPageFirstYear = 1996;

// Where the next character goes: a byte column (8 pixels) and a row offset in bytes (40 per
// scan line), as the original's text cursor (TextByteColumn, TextRowOffset). It lives only while
// one page is printed.
struct TextCursor {
    u16 column = 0;
    u16 row = 0;
};

constexpr u16 kBytesPerScanLine = 40;
constexpr u16 scan_lines(u16 n) { return static_cast<u16>(n * kBytesPerScanLine); }

// Original: DrawFontChar. Records the 8x12 cell at the cursor (relative to the page shown) and
// moves the cursor one column right; a column past the right edge continues on the next scan line.
void draw_font_char(Sim& g, TextCursor& c, u8 character) {
    ScreenScene& d = g.st.frontend.display;
    const u16 at = static_cast<u16>(c.row + c.column);
    ++c.column;
    if (d.text_count >= kMaxScreenTextCells) return;   // the pages use at most 211 cells
    ScreenTextCell& cell = d.text[d.text_count++];
    cell.character = character;
    cell.x = static_cast<i16>((at % kBytesPerScanLine) * 8);
    cell.y = static_cast<i16>(at / kBytesPerScanLine);
}

void print(Sim& g, TextCursor& c, std::string_view s) {
    for (const char character : s) draw_font_char(g, c, static_cast<u8>(character));
}

// Original: PrintDecimalWord. Five positions, leading zeros as spaces except the last digit.
void print_number(Sim& g, TextCursor& c, u16 value) {
    bool leading_done = false;
    for (unsigned place = 10000; place != 0; place /= 10) {
        unsigned digit = 0;
        while (value >= place) {
            value = static_cast<u16>(value - place);
            ++digit;
        }
        if (digit == 0 && place != 1 && !leading_done) {
            draw_font_char(g, c, ' ');
        } else {
            leading_done = true;
            draw_font_char(g, c, static_cast<u8>('0' + digit));
        }
    }
}

// Begin a blank text screen in the startup palette.
void start_text_page(Sim& g) {
    clear_gameplay_picture(g);
    set_dac_block_0_15(g, tables::kStartupDacTable);
    FrontendState& f = g.st.frontend;
    f.display = ScreenScene{};
    f.display.kind = ScreenKind::TextPage;
    f.display.font_segment_word = kFontSegmentWord;
    f.transition_kind = 0;
}

// Clear the text at the end.
void clear_text_page(Sim& g) {
    clear_gameplay_picture(g);
    FrontendState& f = g.st.frontend;
    f.display = ScreenScene{};
    f.transition_kind = 0;
}

// Original: ShowCreditsScreen.
void show_credits_screen(Sim& g) {
    const auto& t = tables::kCreditsText;
    start_text_page(g);
    TextCursor c{1, scan_lines(8)};
    print(g, c, t[0]);
    c.row = static_cast<u16>(c.row + scan_lines(14));
    c.column = 14;
    print(g, c, t[1]);
    c.row = static_cast<u16>(c.row + scan_lines(28));
    c.column = 4;
    print(g, c, t[2]);
    c.row = static_cast<u16>(c.row + scan_lines(14));
    c.column = 11;
    print(g, c, t[3]);
    c.row = static_cast<u16>(c.row + scan_lines(28));
    c.column = 9;
    print(g, c, t[4]);
    c.row = static_cast<u16>(c.row + scan_lines(14));
    c.column = 11;
    print(g, c, t[5]);
    c.column = 15;
    c.row = scan_lines(150);
    print(g, c, t[6]);
    c.column = 2;
    c.row = scan_lines(168);
    print(g, c, t[7]);
    c.row = static_cast<u16>(c.row + scan_lines(12));
    c.column = 0;
    print(g, c, t[8]);
}

}  // namespace

// ---- the late-year page ----------------------------------------------------------------------------

// Original: ShowLateYearCredits.
bool begin_show_late_year_credits(Sim& g) {
    if (g.cfg.clock_year < kTextPageFirstYear) return false;
    const auto& t = tables::kLateYearCreditsText;
    start_text_page(g);
    TextCursor c{5, scan_lines(60)};
    print(g, c, t[0]);
    c.column = 0;
    c.row = static_cast<u16>(c.row + scan_lines(12));
    print(g, c, t[1]);
    print_number(g, c, g.cfg.clock_year);
    print(g, c, t[2]);
    c.column = 1;
    c.row = scan_lines(144);
    print(g, c, t[3]);
    c.column = 3;
    c.row = static_cast<u16>(c.row + scan_lines(12));
    print(g, c, t[4]);
    publish_screen(g);
    begin_wait_for_button_press_release(g);
    g.st.frontend.late_year_credits.phase = TextPagePhase::Wait;
    return true;
}

Pace step_show_late_year_credits(Sim& g) {
    TextPageMachine& m = g.st.frontend.late_year_credits;
    if (m.phase != TextPagePhase::Wait) return Pace::Done;
    const InputPoll poll = g.cfg.record_late_year_input ? InputPoll::Screen : InputPoll::WithoutRecording;
    const Pace p = step_wait_for_button_press_release(g, poll);
    if (p != Pace::Done) return p;
    clear_text_page(g);
    publish_screen(g);
    m.phase = TextPagePhase::Idle;
    return Pace::Done;
}

// ---- the credits -------------------------------------------------------------------------------------

// Original: TryShowCredits.
bool begin_try_show_credits(Sim& g) {
    if (!ctrl_alt_key_gate(g, Key::W)) return false;
    show_credits_screen(g);
    publish_screen(g);
    begin_wait_for_button_press_release(g);
    g.st.frontend.credits.phase = TextPagePhase::Wait;
    return true;
}

Pace step_try_show_credits(Sim& g) {
    TextPageMachine& m = g.st.frontend.credits;
    if (m.phase != TextPagePhase::Wait) return Pace::Done;
    const Pace p = step_wait_for_button_press_release(g);
    if (p != Pace::Done) return p;
    clear_text_page(g);
    set_level_palette(g);
    publish_screen(g);
    m.phase = TextPagePhase::Idle;
    return Pace::Done;
}

}  // namespace pre2
