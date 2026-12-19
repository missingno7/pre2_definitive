// The screens drawn on the 8 KiB display ring: the world map between levels (original:
// ShowWorldMapScrollIn) and the MODE / ENTER CODE screens of the front end (original:
// RunCallbackMapScreen with its per-frame callbacks UpdateModeSelectFrame and
// UpdateCodeEntryFrame, AdvanceMapFrame and DrawFontString).
// Sources: pre2_recon c/screens.c; frontend.md 4-6, passwords.md 5-6, timing.md 7 (both loops
// wait for a display retrace per frame).
//
// The ring (game/scene_screens.hpp) is simulated byte for byte: these screens are not a clean
// scroll (the world map shows the map one row up and starts black; the MOTIF background has a
// black bottom row and seams where the 40-byte row pitch meets the 8 KiB wrap; the text's
// unmasked bytes past the ring's end and its erase at the previous start offset leave their
// marks), and all of that is what the original shows.
#include <string_view>

#include "core/keys.hpp"
#include "game/effects.hpp"
#include "game/input.hpp"
#include "game/present.hpp"
#include "game/scene.hpp"
#include "game/sim.hpp"
#include "game/sound.hpp"
#include "game/tables/frontend.hpp"
#include "game/tables/math.hpp"
#include "game/tables/palettes.hpp"
#include "game/tables/sprites.hpp"
#include "runtime/screens.hpp"

namespace pre2 {

using namespace screens_detail;

namespace {

// ---- the ring ----------------------------------------------------------------------------------
//
// A ring address is a byte of one display row: 8 pixels, 40 bytes per row, 8 KiB in all. The
// screen shows 200 rows from the start address on, wrapping at the end of the ring.

constexpr unsigned kRingMask = 0x1FFF;      // ring addresses wrap at 8 KiB
constexpr unsigned kRowPitch = 40;          // bytes per display row
constexpr int kScreenRows = 200;

constexpr unsigned ring_offset(unsigned row, unsigned byte_column) { return row * kRowPitch + byte_column; }

// Bit 7 of a keyboard byte: the key was released.
constexpr u8 kKeyReleasedBit = 0x80;

// Resource slots of the music these screens start.
constexpr u8 kMusicFrontEndScreens = 1;     // CODE.TRK
constexpr u8 kMusicWorldMap = 2;            // CARTE.TRK

// Byte operations on the ring. Addresses at or past the end of the ring are display memory the
// screen never shows, and nothing reads them back (every read here is masked): writes there are
// dropped.
void ring_write_plane(DisplayRingPixels& ring, unsigned addr, unsigned plane, u8 bits) {
    if (addr >= kDisplayRingBytes) return;
    const unsigned plane_bit = 1u << plane;
    for (unsigned i = 0; i < 8; ++i) {
        u8& px = ring[addr * 8u + i];
        const bool set = ((bits >> (7 - i)) & 1) != 0;
        px = static_cast<u8>(set ? (px | plane_bit) : (px & ~plane_bit));
    }
}

void ring_clear_planes_2_3(DisplayRingPixels& ring, unsigned addr) {
    if (addr >= kDisplayRingBytes) return;
    for (unsigned i = 0; i < 8; ++i) ring[addr * 8u + i] &= 3;
}

// A copy of one byte with all four planes (both addresses inside the ring).
void ring_copy_byte(DisplayRingPixels& ring, unsigned dst, unsigned src) {
    for (unsigned i = 0; i < 8; ++i) ring[dst * 8u + i] = ring[src * 8u + i];
}

// ---- the map font ------------------------------------------------------------------------------
//
// The MODE / ENTER CODE text uses eight pre-shifted copies of the map font, one per pixel phase
// of the scroll. A copy is 0x1080 bytes: 0x560 source words of ALLFONTS from offset 0x1FE0, each
// (first byte = left) shifted right by the phase into three bytes, then 0x30 zero words (glyph 0x2B,
// the blank). Source bytes past the end of the 10528-byte font read 0 (assets.md 8.3). The copies
// are a pure function of the font, so a byte is computed when it is read.
//
// A glyph is 0x60 bytes: two planes (2 and 3) of 16 rows of three bytes. Rows 2..13 are drawn.

constexpr unsigned kFontPhaseBytes = 0x1080;   // one pixel-phase copy
constexpr unsigned kFontSource = 0x1FE0;       // the map font's offset in ALLFONTS
constexpr unsigned kFontSourceWords = 0x560;
constexpr unsigned kFontRowBytes = 3;          // a shifted 16-pixel row spans three bytes
constexpr unsigned kGlyphPlaneRows = 16;
constexpr unsigned kGlyphBytes = 2 * kGlyphPlaneRows * kFontRowBytes;
constexpr unsigned kGlyphTopRows = 2;          // rows above the drawn part
constexpr int kGlyphDrawnRows = 12;
constexpr unsigned kBlankGlyph = 0x2B;

u8 map_font_byte(const std::vector<u8>& font, unsigned offset) {
    const unsigned phase = offset / kFontPhaseBytes, in_copy = offset % kFontPhaseBytes;
    if (phase >= 8 || in_copy >= kFontSourceWords * kFontRowBytes) return 0;
    const unsigned word = in_copy / kFontRowBytes, byte_of_row = in_copy % kFontRowBytes;
    const unsigned source = kFontSource + 2 * word;
    const u32 left = source < font.size() ? font[source] : 0;
    const u32 right = source + 1 < font.size() ? font[source + 1] : 0;
    const u32 row = ((left << 16) | (right << 8)) >> phase;
    return static_cast<u8>(row >> (8 * (2 - byte_of_row)));
}

// The glyph of a character: digits 0..9, letters from 10 on, the space is the blank glyph.
// Returns false at the end of the string (any character below '0' other than the space).
bool glyph_of(u8 character, unsigned& glyph) {
    if (character == ' ') {
        glyph = kBlankGlyph;
        return true;
    }
    if (character < '0') return false;
    glyph = character - '0';
    if (glyph > 9) glyph -= 7;   // 'A' follows '9'
    return true;
}

// Original: DrawFontString. Each character advances the text cursor first, erases planes 2 and 3
// of its cell, then draws the glyph into planes 2 and 3 over the background in planes 0 and 1.
void draw_font_string(Sim& g, std::string_view text) {
    FrontendState& f = g.st.frontend;
    const std::vector<u8>& font = g.game_assets().font.raw;
    for (const char character : text) {
        unsigned glyph = 0;
        if (!glyph_of(static_cast<u8>(character), glyph)) return;
        f.text_cursor_offset = static_cast<u16>(f.text_cursor_offset + f.text_advance);
        // The cell's first drawn row, relative to the screen start.
        const unsigned cell = f.text_cursor_offset + kGlyphTopRows * kRowPitch;

        // quirk: the erase uses the previous start offset (frontend.md 4), so after a scroll step
        // it clears planes 2 and 3 of other bytes than those drawn.
        unsigned erase = cell + f.prev_screen_start_offset;
        for (int row = 0; row < kGlyphDrawnRows; ++row) {
            erase &= kRingMask;
            for (unsigned b = 0; b < kFontRowBytes; ++b) ring_clear_planes_2_3(f.ring, erase + b);
            erase += kRowPitch;
        }

        unsigned source = glyph * kGlyphBytes + f.text_font_bank + kGlyphTopRows * kFontRowBytes;
        unsigned dst = cell + f.screen_start_offset;
        for (unsigned plane = 2; plane <= 3; ++plane) {
            for (int row = 0; row < kGlyphDrawnRows; ++row) {
                dst &= kRingMask;   // the bytes right of a row are not wrapped (see ring_write_plane)
                for (unsigned b = 0; b < kFontRowBytes; ++b) ring_write_plane(f.ring, dst + b, plane, map_font_byte(font, source + b));
                source += kFontRowBytes;
                dst += kRowPitch;
            }
            source += (kGlyphPlaneRows - kGlyphDrawnRows) * kFontRowBytes;   // to the next plane's first drawn row
            dst -= kGlyphDrawnRows * kRowPitch;
        }
    }
}

// The display start of the frame from the scroll position, and the start of the frame before.
void set_screen_start(FrontendState& f) {
    const unsigned start = (kRowPitch * f.map_scroll_y + f.map_scroll_x / 8u) & kRingMask;
    f.prev_screen_start_offset = f.screen_start_offset;
    f.screen_start_offset = static_cast<u16>(start);
}

// The semantic fields of the ring view (for presentations that redraw the screen their own way).
void sync_ring_view(FrontendState& f) {
    RingView& v = f.display.ring;
    v.scroll_x = static_cast<i16>(f.map_scroll_x);   // the scroll positions are 16-bit two's complement
    v.scroll_y = static_cast<i16>(f.map_scroll_y);
    v.wave_phase = f.wave_phase;
    v.expert_flag = f.expert_flag;
    v.code_box = f.code_box;
    v.code_state = f.code_entry_state;
}

void start_ring_display(GameState& s, RingScreen screen) {
    FrontendState& f = s.frontend;
    f.display = ScreenScene{};
    f.display.kind = ScreenKind::Ring;
    f.display.ring.screen = screen;
    f.display.ring.start = f.screen_start_offset;
    f.display.ring.pel = s.video.ring_pixel_pan;
    f.transition_kind = 0;
}

// ---- MODE and ENTER CODE: the per-frame scroll and the callbacks --------------------------------

// Original: AdvanceMapFrame. The background scrolls 4 pixels left per frame; on a CPU better than
// the slowest class it also waves up and down with the sine table (up to 4 rows per frame). The
// text is drawn with the font copy of the pixel phase the scroll had before this step.
void advance_map_frame(Sim& g) {
    FrontendState& f = g.st.frontend;
    const u16 old_scroll_x = f.map_scroll_x;
    f.map_scroll_x = static_cast<u16>(old_scroll_x - 4);
    f.prev_map_scroll_x = old_scroll_x;
    f.motif_x = static_cast<u16>((f.motif_x + kMotifPeriodX - 4) % kMotifPeriodX);
    ++f.wave_phase;
    if (g.cfg.cpu_class != 0) {
        const int wave_dy = tables::kSineTable[f.wave_phase] >> 4;   // -4..4 rows
        const u16 old_scroll_y = f.map_scroll_y;
        f.map_scroll_y = static_cast<u16>(old_scroll_y + wave_dy);
        f.prev_map_scroll_y = old_scroll_y;
        f.motif_y = static_cast<u16>((f.motif_y + kMotifPeriodY + wave_dy) % kMotifPeriodY);
    }
    f.text_font_bank = static_cast<u16>((old_scroll_x & 7) * kFontPhaseBytes);
}

bool space_or_enter(const Sim& g) {
    const auto& down = g.st.input.key_down_table;
    return (down[key_index(Key::Space)] | down[key_index(Key::Enter)]) != 0;
}

// Original: UpdateModeSelectFrame. "MODE" and BEGINNER / EXPERT; an arrow key toggles the
// difficulty, Space / Enter held leaves the screen. Key releases are ignored; any other key press
// is consumed.
void update_mode_select_frame(Sim& g) {
    FrontendState& f = g.st.frontend;
    advance_map_frame(g);
    f.text_advance = 4;
    f.text_cursor_offset = static_cast<u16>(ring_offset(78, 8));
    draw_font_string(g, tables::kTextMode);
    f.text_cursor_offset = static_cast<u16>(ring_offset(112, 5));
    f.text_advance = 3;
    draw_font_string(g, f.expert_flag == 0 ? tables::kTextBeginner : tables::kTextExpert);
    const u8 key = g.st.input.last_scan_code;
    if (key & kKeyReleasedBit) return;
    if (space_or_enter(g)) {
        ++f.screen_exit_requested;
        return;
    }
    g.st.input.last_scan_code = 0;
    if (key == key_index(Key::Up) || key == key_index(Key::Left) || key == key_index(Key::Right) || key == key_index(Key::Down))
        f.expert_flag ^= 1;
}

// ---- the level code ----------------------------------------------------------------------------

enum CodeEntryState : u8 { kCodeTyping = 0, kCodeWrong = 1, kCodeDone = 2 };

constexpr u16 kWrongCodeFrames = 140;     // the wrong code stays on screen this long (2 s)
constexpr unsigned kLevelsPerMode = 10;   // codes 0..9 are beginner levels, 10..19 expert

// The four boxes empty again.
void reset_code_boxes(FrontendState& f) {
    f.code_box = {{'[', '[', '[', '['}};
    f.code_entry_state = kCodeTyping;
    f.code_input_count = 0;
}

// A code accepted for code index `index` (0..19): the level and the difficulty it starts.
void accept_code(Sim& g, unsigned index) {
    const bool expert = index >= kLevelsPerMode;
    g.st.game.current_level = static_cast<u8>(expert ? index - kLevelsPerMode : index);
    g.st.frontend.expert_flag = expert ? 1 : 0;
    g.st.frontend.code_entry_state = kCodeDone;
}

constexpr u16 rotate_right16(u16 v) { return static_cast<u16>((v >> 1) | (v << 15)); }
constexpr u8 rotate_left8(u8 v) { return static_cast<u8>((v << 1) | (v >> 7)); }

// The hidden cheat (passwords.md 6): the last three wrong codes hash to a fixed triple (they were
// DEAD or ADDE, C0DE, F00D); the next code is then a code index + 1 instead of a level code.
bool cheat_history_matches(const FrontendState& f) {
    const u16 oldest = f.code_history0, middle = f.code_history1, latest = f.code_history2;
    const u16 r = rol16(oldest, 2);
    const u16 bytes_product = static_cast<u16>((r & 0xFF) * (r >> 8));
    const u32 product = static_cast<u32>(bytes_product ^ middle) * latest;
    const u16 product_low = static_cast<u16>(product), product_high = static_cast<u16>(product >> 16);
    const u16 mixed = rotate_right16(static_cast<u16>(product_low + middle));
    const u8 mixed_high = static_cast<u8>(mixed >> 8);
    const u8 mixed_low = static_cast<u8>(rotate_left8(static_cast<u8>(mixed)) ^ mixed_high);
    const u16 check = static_cast<u16>(((mixed_high << 8) | mixed_low) ^ latest);
    return product_low == 0x36C8 && check == 0x8BD1 && product_high == 0x8E71;
}

// Four digits typed: the cheat, then the level codes of this machine (indexes 0..18; expert
// level 9 has no code); a wrong code goes into the history and is shown for a while.
void check_code(Sim& g) {
    FrontendState& f = g.st.frontend;
    f.code_error_timer = 0;
    if (cheat_history_matches(f)) {
        const u16 cheat_index = static_cast<u16>(f.code_value - 1);   // 0000 wraps past the range
        if (cheat_index < 2 * kLevelsPerMode) {
            accept_code(g, cheat_index);
            return;
        }
    }
    for (u16 index = 0; index < 2 * kLevelsPerMode - 1; ++index) {
        if (compute_password_code(g, index) == f.code_value) {
            accept_code(g, index);
            return;
        }
    }
    f.code_history0 = f.code_history1;
    f.code_history1 = f.code_history2;
    f.code_history2 = f.code_value;
    f.code_entry_state = kCodeWrong;
}

// The value of a hexadecimal digit character ('0'..'9', 'A'..'F').
unsigned hex_digit_value(u8 digit) {
    const unsigned v = digit - '0';
    return v > 9 ? v - 7 : v;
}

// Original: UpdateCodeEntryFrame. "ENTER CODE" and the four boxes. A wrong code stays for 140
// frames; an accepted code leaves the screen. Otherwise a key press types a digit (the scan
// table gives '0'..'9', 'A'..'F', or '-' for any other key, which is ignored) and Space / Enter
// held cancels.
void update_code_entry_frame(Sim& g) {
    FrontendState& f = g.st.frontend;
    advance_map_frame(g);
    f.text_advance = 3;
    f.text_cursor_offset = static_cast<u16>(ring_offset(70, 2));
    draw_font_string(g, tables::kTextEnterCode);
    f.text_advance = 4;
    f.text_cursor_offset = static_cast<u16>(ring_offset(120, 9));
    std::array<char, 4> boxes{};
    for (std::size_t i = 0; i < boxes.size(); ++i) boxes[i] = static_cast<char>(f.code_box[i]);
    draw_font_string(g, std::string_view(boxes.data(), boxes.size()));

    if (f.code_entry_state == kCodeWrong) {
        ++f.code_error_timer;
        if (f.code_error_timer >= kWrongCodeFrames) reset_code_boxes(f);
        return;
    }
    if (f.code_entry_state == kCodeDone) {
        ++f.screen_exit_requested;
        reset_code_boxes(f);
        return;
    }
    const u8 key = g.st.input.last_scan_code;
    if (key & kKeyReleasedBit) return;
    if (space_or_enter(g)) {
        ++f.screen_exit_requested;
        reset_code_boxes(f);
        return;
    }
    g.st.input.last_scan_code = 0;
    const u8 digit = static_cast<u8>(tables::kCodeScanCharTable[key]);
    if (digit == '-') return;
    // The code is the last four digits typed, as a 16-bit number.
    f.code_value = static_cast<u16>((f.code_value << 4) | hex_digit_value(digit));
    f.code_box[f.code_input_count & 3] = digit;   // the count is 0..3 while typing
    ++f.code_input_count;
    if (f.code_input_count < 4) return;
    check_code(g);
}

// ---- MODE / ENTER CODE screen loop -------------------------------------------------------------

enum MapScreenPhase : u8 {
    kMapScreenIdle = 0,
    kMapScreenShowFrame,    // set the display start, wait for the retrace
    kMapScreenNextFrame,    // the frame's callback and the background repair
    kMapScreenFadeOut,
};

// MOTIF.SQZ: two planes (the background uses colours 0..3) of 200 rows.
constexpr unsigned kMotifBytes = kScreenRows * kRowPitch;

// The background repeats every 199 rows: the rows that scroll in are copies of those that left.
constexpr unsigned kMotifPeriodBytes = kMotifPeriodY * kRowPitch;

// When the scroll crosses a byte column (every second frame), the column now entering at the left
// edge is a copy of the right edge column: the background repeats every 40 bytes.
void repair_entering_column(FrontendState& f) {
    unsigned src = f.screen_start_offset + kRowPitch - 1;
    unsigned dst = src - kRowPitch;
    for (int row = 0; row < kScreenRows; ++row) {
        src &= kRingMask;
        dst &= kRingMask;
        ring_copy_byte(f.ring, dst, src);
        src += kRowPitch;
        dst += kRowPitch;
    }
}

// The rows the wave moved into view (41 bytes per row: one byte left of the window as well) are
// copies of the rows one background period away.
void repair_entering_rows(FrontendState& f) {
    // The scroll positions are 16-bit and wrap; their difference is the frame's wave step.
    const int wave_dy = static_cast<i16>(f.map_scroll_y - f.prev_map_scroll_y);
    if (wave_dy == 0) return;
    unsigned src = f.screen_start_offset - 1u;
    unsigned dst = 0;
    if (wave_dy > 0) {   // moved down: the top rows again at the bottom
        dst = src + kMotifPeriodBytes;
    } else {             // moved up: the bottom rows again at the top
        src -= kRowPitch * static_cast<unsigned>(-wave_dy);
        dst = src;
        src += kMotifPeriodBytes;
    }
    const int bytes = static_cast<int>(kRowPitch + 1) * (wave_dy > 0 ? wave_dy : -wave_dy);
    for (int i = 0; i < bytes; ++i) {
        src &= kRingMask;
        dst &= kRingMask;
        ring_copy_byte(f.ring, dst, src);
        ++src;
        ++dst;
    }
}

}  // namespace

namespace screens_detail {

// Original: RunCallbackMapScreen, up to its first frame.
void begin_run_callback_map_screen(Sim& g, MapScreenCallback callback) {
    FrontendState& f = g.st.frontend;
    f.frame_callback = callback;
    // The loads below (CODE.TRK, MOTIF.SQZ) outlast the key press that led here (config.hpp).
    if (g.cfg.load_outlasts_key) g.st.input.last_scan_code |= kKeyReleasedBit;
    activate_resource_slot(g, kMusicFrontEndScreens);
    g.st.video.display_blanked = true;
    // MOTIF.SQZ: planes 0 and 1 (8000 bytes each) at the ring's start. The caller's video mode
    // set has just cleared display memory, so planes 2-3 and the bytes past 8000 are 0.
    const assets::IndexedImage& motif = g.game_assets().motif.image;
    f.ring.fill(0);
    for (unsigned addr = 0; addr < kMotifBytes; ++addr) {
        const int x0 = static_cast<int>(addr % kRowPitch) * 8, y = static_cast<int>(addr / kRowPitch);
        for (int i = 0; i < 8; ++i) f.ring[addr * 8u + static_cast<unsigned>(i)] = static_cast<u8>(motif.at(x0 + i, y) & 3);
    }
    f.map_scroll_x = 0;
    f.map_scroll_y = 0;
    f.motif_x = 0;
    f.motif_y = 0;
    f.prev_map_scroll_x = 0;
    f.prev_map_scroll_y = 0;
    f.code_input_count = 0;
    f.screen_exit_requested = 0;
    f.code_entry_state = kCodeTyping;
    f.text_advance = 4;
    f.wave_phase = 2;
    f.screen_first_frame = 1;
    set_dac_block_0_15(g, tables::kMapScreenPalette);
    start_ring_display(g.st, callback == MapScreenCallback::ModeSelect ? RingScreen::ModeSelect : RingScreen::CodeEntry);
    f.map_screen.phase = kMapScreenShowFrame;
}

Pace step_run_callback_map_screen(Sim& g) {
    FrontendState& f = g.st.frontend;
    MapScreenMachine& m = f.map_screen;
    for (;;) {
        switch (m.phase) {
        case kMapScreenShowFrame:
            set_screen_start(f);
            sync_ring_view(f);
            publish_screen(g);
            m.phase = kMapScreenNextFrame;
            return Pace::Retrace;
        case kMapScreenNextFrame: {
            const bool first_frame = f.screen_first_frame != 0;
            f.screen_first_frame = 0;
            if (!first_frame) {
                // The pel panning write also turns the video output back on.
                g.st.video.ring_pixel_pan = static_cast<u8>(f.map_scroll_x & 7);
                g.st.video.display_blanked = false;
            }
            f.display.ring.start = f.screen_start_offset;
            f.display.ring.pel = g.st.video.ring_pixel_pan;
            f.display.ring.motif_x = f.motif_x;   // of the scroll this start and pel were made from
            f.display.ring.motif_y = f.motif_y;
            if (f.frame_callback == MapScreenCallback::ModeSelect) update_mode_select_frame(g);
            else update_code_entry_frame(g);
            if ((f.prev_map_scroll_x & 8) != (f.map_scroll_x & 8)) repair_entering_column(f);
            repair_entering_rows(f);
            if (f.screen_exit_requested == 0) {
                m.phase = kMapScreenShowFrame;
                continue;
            }
            sync_ring_view(f);
            begin_fade_out_palette_to_black(g);
            m.phase = kMapScreenFadeOut;
            [[fallthrough]];
        }
        case kMapScreenFadeOut: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            m.phase = kMapScreenIdle;
            return Pace::Done;
        }
        default: return Pace::Done;
        }
    }
}

}  // namespace screens_detail

// ---- the world map -----------------------------------------------------------------------------

namespace {

enum WorldMapPhase : u8 {
    kWorldMapIdle = 0,
    kWorldMapScrollShow,    // set the display start, wait for the retrace
    kWorldMapScrollStep,    // one pixel of scroll, a new map column every 8
    kWorldMapHoldShow,
    kWorldMapHoldStep,
    kWorldMapFadeOut,
};

constexpr u16 kWorldMapScrollStart = 8;
constexpr u16 kWorldMapScrollEnd = 640;   // the map's width
constexpr u8 kWorldMapHoldRetraces = 70;  // about one second, cut short by fire

// Map byte column `col` (all four planes, 200 rows) copied into the ring at ring address col +
// 40 * row. The map is MAP.SQZ with the stage marker stamped over it (a non-zero marker pixel
// replaces the map's).
void copy_world_map_column(Sim& g, unsigned col) {
    FrontendState& f = g.st.frontend;
    const WorldMapMachine& m = f.world_map;
    const assets::IndexedImage& map = g.game_assets().world_map.image;
    const assets::SpriteFrame& marker = g.game_assets().sprites[tables::kMapMarkerFrame];
    const int stamp_w = (marker.width / 8) * 8;   // the stamp covers whole bytes
    const int stamp_h = marker.height;
    unsigned addr = col;
    for (int row = 0; row < kScreenRows; ++row) {
        addr &= kRingMask;
        for (int i = 0; i < 8; ++i) {
            const int x = static_cast<int>(col) * 8 + i;
            u8 c = map.at(x, row);
            const int mx = x - m.marker_x, my = row - m.marker_y;
            if (mx >= 0 && mx < stamp_w && my >= 0 && my < stamp_h) {
                const u8 s = marker.pixels[static_cast<std::size_t>(my) * marker.width + static_cast<std::size_t>(mx)];
                if (s != 0) c = s;
            }
            f.ring[addr * 8u + static_cast<unsigned>(i)] = c;
        }
        addr += kRowPitch;
    }
}

}  // namespace

// Original: ShowWorldMapScrollIn, up to its first frame. The stage marker of the current level is
// stamped into the map, which then scrolls in from the right.
void begin_show_world_map_scroll_in(Sim& g) {
    FrontendState& f = g.st.frontend;
    WorldMapMachine& m = f.world_map;
    g.st.video.display_blanked = true;
    activate_resource_slot(g, kMusicWorldMap);
    // MAP.SQZ with the marker (sprite frame 457) stamped at byte column x / 8, row (y - 32) mod
    // 256 of the level's map node. Every node keeps the stamp inside the 640x200 map.
    const tables::MapNode node = tables::kMapNodes[g.st.game.current_level];
    m.marker_level = g.st.game.current_level;
    m.marker_x = static_cast<i16>((node.x / 8) * 8);
    m.marker_y = static_cast<u8>(node.y - 32);   // the row is a byte
    f.map_scroll_y = 0;
    f.prev_map_scroll_x = 0;
    f.prev_map_scroll_y = 0;
    f.map_scroll_x = kWorldMapScrollStart;
    set_dac_block_0_15(g, tables::kWorldMapPalette);
    g.st.video.display_blanked = false;
    // The play flow sets the video mode right before: display memory is clear, so the ring starts
    // black.
    f.ring.fill(0);
    start_ring_display(g.st, RingScreen::WorldMap);
    f.display.ring.marker_level = m.marker_level;
    f.display.ring.marker_x = m.marker_x;
    f.display.ring.marker_y = m.marker_y;
    f.display.ring.marker_frame = tables::kMapMarkerFrame;
    m.phase = kWorldMapScrollShow;
}

Pace step_show_world_map_scroll_in(Sim& g) {
    FrontendState& f = g.st.frontend;
    WorldMapMachine& m = f.world_map;
    for (;;) {
        switch (m.phase) {
        case kWorldMapScrollShow:
            set_screen_start(f);
            poll_input_state(g);
            sync_ring_view(f);
            publish_screen(g);
            m.phase = kWorldMapScrollStep;
            return Pace::Retrace;
        case kWorldMapScrollStep: {
            g.st.video.ring_pixel_pan = static_cast<u8>(f.map_scroll_x & 7);
            g.st.video.display_blanked = false;
            f.display.ring.start = f.screen_start_offset;
            f.display.ring.pel = g.st.video.ring_pixel_pan;
            const unsigned scroll_x = f.map_scroll_x;
            ++f.map_scroll_x;
            if (scroll_x % 8 == 0) copy_world_map_column(g, scroll_x / 8 - 1);
            if (g.st.input.input_fire) {
                m.phase = kWorldMapFadeOut;
                begin_fade_out_palette_to_black(g);
                break;
            }
            if (f.map_scroll_x >= kWorldMapScrollEnd) {
                m.hold = kWorldMapHoldRetraces;
                m.phase = kWorldMapHoldShow;
                break;
            }
            m.phase = kWorldMapScrollShow;
            break;
        }
        case kWorldMapHoldShow:
            sync_ring_view(f);
            publish_screen(g);
            m.phase = kWorldMapHoldStep;
            return Pace::Retrace;
        case kWorldMapHoldStep:
            poll_input_state(g);
            --m.hold;
            if (g.st.input.input_fire || m.hold == 0) {
                m.phase = kWorldMapFadeOut;
                begin_fade_out_palette_to_black(g);
                break;
            }
            m.phase = kWorldMapHoldShow;
            break;
        case kWorldMapFadeOut: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            g.st.input.last_scan_code = 0;
            g.st.per_life.outcome.game_end = GameEnd::None;
            m.phase = kWorldMapIdle;
            return Pace::Done;
        }
        default: return Pace::Done;
        }
    }
}

}  // namespace pre2
