// Present: the HUD strip and the exit-tally panel (recon c/level.c cs:454E..4803, 5139..520B).
//
// Destinations are the original's byte offsets d relative to DrawPage: rows 176..199 are the HUD
// strip of the composing image (strip x = (d % 40) * 8, y = d / 40 - 176), rows above are play-field
// glyphs of a cleared image (PanelGlyph at x = (d % 40) * 8, y = d / 40). The copy to DisplayPage
// is a copy into the shown image record.
#include <array>
#include <string_view>

#include "game/level.hpp"
#include "game/present.hpp"
#include "game/present_internal.hpp"
#include "game/tables/items.hpp"
#include "game/tables/text.hpp"

namespace pre2 {

using namespace present_detail;

namespace {

constexpr int kHudCopyRows = 23;          // 398h bytes

using Digits = std::array<u8, 10>;

// One opaque HUD-sheet / font / sprite-glyph draw at DrawPage + d.
void record_glyph(Sim& g, HudArt art, u8 index, u16 d) {
    const int x = (d % 40) * 8;
    const int y = d / 40;
    PresentImage& img = composing(g);
    if (y >= kHudTop) {
        if (!img.game.hud.draw(art, index, x, y - kHudTop)) unreachable_quirk("HUD: more elements than Scene capacity");
    } else {
        PanelGlyph p;
        p.art = art;
        p.index = index;
        p.x = static_cast<i16>(x);
        p.y = static_cast<i16>(y);
        push_or_trap(img.game.panel, p, "tally panel: more glyphs than Scene capacity");
    }
}

// hud_dirty_inc (level.c): HudDirtyCount + 1.
void hud_dirty_inc(Sim& g) { g.st.present.hud_dirty_count = b8(g.st.present.hud_dirty_count + 1); }

// ClearBonusLetterRow (cs:46EE): the BONUS box art at DrawPage + 1BA1h (strip x 264, y 0).
void clear_bonus_letter_row(Sim& g) {
    if (!composing(g).game.hud.draw(HudArt::BonusBox, 0, 264, 0)) unreachable_quirk("HUD: more elements than Scene capacity");
    hud_dirty_inc(g);
}

// BlitHudGlyph (level.c): a 16x12 HUD glyph; counts a HUD write.
void blit_hud_glyph(Sim& g, u8 glyph, u16 d) {
    record_glyph(g, HudArt::Glyph, glyph, d);
    hud_dirty_inc(g);
}

// BlitHudDigit (level.c): a 16x11 digit; counts a HUD write.
void blit_hud_digit(Sim& g, u8 digit, u16 d) {
    record_glyph(g, HudArt::Digit, digit, d);
    hud_dirty_inc(g);
}

// BlitHudSpriteGlyph (level.c): sprite frame F1h + (i8)index.
// quirk: no HUD write is counted (level.c BlitHudSpriteGlyph).
void blit_hud_sprite_glyph(Sim& g, u8 index, u16 d) { record_glyph(g, HudArt::SpriteGlyph, index, d); }

// FormatDecimal32 (level.c): ten ASCII digits of hi:lo by repeated subtraction of the powers of ten.
Digits format_decimal32(u16 hi, u16 lo) {
    u32 v = static_cast<u32>(hi) << 16 | lo;
    Digits out{};
    for (std::size_t k = 0; k < 10; ++k) {
        const tables::PowerOfTen& p = tables::kPowersOfTen[9 - k];
        const u32 pw = static_cast<u32>(p.high) << 16 | p.low;
        u8 digit = '0';
        while (v >= pw) {
            v -= pw;
            ++digit;
        }
        out[k] = digit;
    }
    return out;
}

// DrawHudText (level.c): a space advances one cell, any other byte is sprite glyph (byte - 41h).
void draw_hud_text(Sim& g, std::string_view text, u16 d) {
    for (const char ch : text) {
        const u8 c = static_cast<u8>(ch);
        if (c != 0x20) blit_hud_sprite_glyph(g, b8(c - 0x41), d);
        d = w16(d + 2);
    }
}

void copy_hud_to_shown(Sim& g) {
    if (!shown(g).game.hud.copy(composing(g).game.hud, 0, 0, kScreenWidth, kHudCopyRows))
        unreachable_quirk("HUD: more elements than Scene capacity");
}

}  // namespace

// DrawStatusBarBackground (cs:454E).
void draw_status_bar_background(Sim& g) {
    PresentState& ps = g.st.present;
    ps.hud_cache_score_high = 0xFFFF;
    ps.hud_cache_lives = 0xFF;
    ps.hud_cache_energy = 0xFF;
    ps.hud_cache_bonus = 0xFF;
    if (!composing(g).game.hud.draw(HudArt::Background, 0, 0, 0)) unreachable_quirk("HUD: more elements than Scene capacity");
    copy_hud_to_shown(g);
    publish_gameplay_scene(g);
}

// UpdateHud (cs:45AF).
void update_hud(Sim& g) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    if (s.per_life.respawn_state != 0) return;
    award_extra_lives(g);
    ps.hud_dirty_count = 0;

    const u8 lives = s.game.lives;
    if (ps.hud_cache_lives != lives) {
        ps.hud_cache_lives = lives;
        const u8 shown_lives = lives <= 9 ? lives : 9;   // quirk: capped at 9 on the display
        blit_hud_glyph(g, shown_lives, 0x1CED);
    }

    const u16 lo = s.game.score_low;
    const u16 hi = s.game.score_high;
    if (ps.hud_cache_score_low != lo || ps.hud_cache_score_high != hi) {
        ps.hud_cache_score_low = lo;
        ps.hud_cache_score_high = hi;
        const Digits digits = format_decimal32(hi, lo);
        u16 di = 0x1CF1;
        for (std::size_t k = 4; k < 10; ++k) {          // the six low digits, then '$'
            blit_hud_glyph(g, b8(digits[k] - 0x30), di);
            di = w16(di + 2);
        }
        blit_hud_glyph(g, 0, di);                       // the fixed 0 digit
    }

    const u8 energy = s.life.energy;
    if (ps.hud_cache_energy != energy) {
        ps.hud_cache_energy = energy;
        u8 ah = energy;
        u8 dl = 3;
        u16 di = 0x1D01;
        if (ah != 0) {                                  // quirk: dl wraps when Energy > 3
            do {
                blit_hud_glyph(g, 0x0A, di);
                di = w16(di + 2);
                dl = b8(dl - 1);
                ah = b8(ah - 1);
            } while (ah != 0);
        }
        if (dl != 0) {
            do {
                blit_hud_glyph(g, 0x0B, di);
                di = w16(di + 2);
                dl = b8(dl - 1);
            } while (dl != 0);
        }
    }

    u8 bits;
    bool redraw_bonus = true;
    if (s.per_life.bonus_flash_timer != 0) {
        ps.hud_cache_bonus = 0xFF;
        bits = (lo8(s.per_life.sprite_pass_counter) & 1) ? 0x1F : 0x00;
    } else {
        bits = s.game.bonus_letter_mask;
        if (ps.hud_cache_bonus == bits) redraw_bonus = false;
        else ps.hud_cache_bonus = bits;
    }
    if (redraw_bonus) {
        clear_bonus_letter_row(g);
        u8 letter = 0x0C;
        std::size_t k = 0;
        do {
            const u16 di = tables::kBonusLetterPositions[k++];
            const bool lit = (bits & 1) != 0;
            bits = static_cast<u8>(bits >> 1);
            if (lit) blit_hud_glyph(g, letter, di);
            ++letter;
        } while (letter <= 0x10);
    }

    if (ps.hud_dirty_count != 0) {
        copy_hud_to_shown(g);
        publish_gameplay_scene(g);
    }
}

// RenderTallyPercent (cs:5139).
void render_tally_percent(Sim& g) {
    const LevelState& lv = g.st.level;
    draw_hud_text(g, tables::kTextLevelCompleted, 0x410);
    u16 pct = 0x64;
    const u16 total = w16(lv.secret_cell_total + lv.level_item_total);
    if (total != 0) {
        const u16 sum = w16(lv.secret_cells_revealed + lv.level_items_collected);
        // quirk: the low byte of the collected count times 100 (level.c RenderTallyPercent).
        const u16 prod = w16((sum & 0xFF) * 100);
        pct = static_cast<u16>(prod / total);
    }
    const Digits digits = format_decimal32(0, pct);
    std::size_t k = 7;
    u16 di = 0x430;
    if (digits[k] == 0x30) ++k;                          // a leading zero is not drawn
    for (; k < 10; ++k) {
        blit_hud_digit(g, b8(digits[k] - 0x30), di);
        di = w16(di + 2);
    }
    blit_hud_sprite_glyph(g, 0x1A, di);
}

// RenderTallyPanel (cs:51A3).
void render_tally_panel(Sim& g) {
    draw_hud_text(g, tables::kTextScore, 0x230);
    const Digits digits = format_decimal32(g.st.game.score_high, g.st.game.score_low);
    u16 di = 0x23C;
    for (std::size_t k = 4; k < 10; ++k) {
        blit_hud_digit(g, b8(digits[k] - 0x30), di);
        di = w16(di + 2);
    }
    blit_hud_digit(g, 0, di);
    render_tally_percent(g);
}

}  // namespace pre2
