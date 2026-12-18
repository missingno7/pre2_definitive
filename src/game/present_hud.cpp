// Present: the HUD strip and the end-of-level tally panel (recon c/level.c: DrawStatusBarBackground,
// UpdateHud, RenderTallyPercent, RenderTallyPanel and their glyph helpers).
//
// The original addresses a glyph by its byte offset into the 320x200 page: 40 bytes per line, one
// byte per 8 pixels (page_offset). Glyphs advance by 2 bytes (16 pixels) and a run of them wraps
// into the next pixel line at the right edge, so positions are kept as page offsets, the
// original's placement rule. No run reaches the edge in play (the longest would be the empty
// hearts of an energy above 3, which no pickup gives), but the rule stays defined for any state;
// the places of the BONUS letters (kBonusLetterPositions) are page offsets too. Lines 176..199 are
// the HUD strip of the composing image (strip y = line - 176); lines above are tally-panel glyphs
// of a cleared image (PanelGlyph). Showing the HUD is a copy into the shown image.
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

constexpr int kPageBytesPerLine = 40;
constexpr u16 kGlyphAdvance = 2;          // page bytes of one 16-pixel glyph

// The page offset of pixel (x, y); x is a multiple of 8.
constexpr u16 page_offset(int x, int y) { return static_cast<u16>(y * kPageBytesPerLine + x / 8); }

constexpr u16 kLivesAt = page_offset(40, 185);
constexpr u16 kScoreAt = page_offset(72, 185);
constexpr u16 kHeartsAt = page_offset(200, 185);
constexpr int kBonusBoxX = 264;
constexpr u16 kTallyScoreTextAt = page_offset(0, 14);
constexpr u16 kTallyScoreAt = page_offset(96, 14);
constexpr u16 kTallyCompletedTextAt = page_offset(0, 26);
constexpr u16 kTallyPercentAt = page_offset(256, 26);
constexpr int kHudCopyRows = 23;          // the strip, 23 lines of 40 bytes
// Cache values the fields do not hold in play: the next update_hud redraws the field.
constexpr u16 kHudCacheInvalidWord = 0xFFFF;
constexpr u8 kHudCacheInvalidByte = 0xFF;

// HUD glyphs (HudArt::Glyph): 0..9 the digits, then the heart pips and the BONUS letters.
constexpr u8 kGlyphHeartFull = 10;
constexpr u8 kGlyphHeartEmpty = 11;
constexpr u8 kGlyphLetterB = 12;          // B, O, N, U, S: 12..16
constexpr unsigned kHearts = 3;
constexpr u8 kLivesShownMax = 9;
constexpr u8 kSpriteGlyphPercent = 26;    // the '%' sprite glyph, after 'Z'

using Digits = std::array<u8, 10>;        // ASCII, most significant first
constexpr std::size_t kSixLowDigits = 4;  // digits[4..9]
constexpr std::size_t kThreeLowDigits = 7;

u8 digit_value(u8 ascii_digit) { return static_cast<u8>(ascii_digit - '0'); }

// One opaque HUD-sheet / font / sprite-glyph draw at page offset `at`.
void record_glyph(Sim& g, HudArt art, u8 index, u16 at) {
    const int x = (at % kPageBytesPerLine) * 8;
    const int y = at / kPageBytesPerLine;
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

// The original's blitters count their HUD writes into HudDirtyCount (BlitHudSpriteGlyph does
// not); only UpdateHud reads the count, which it clears first, so it is a local of update_hud
// and the blitters here do not count.

// Original: ClearBonusLetterRow. The empty BONUS box art at strip (264, 0).
void clear_bonus_letter_row(Sim& g) {
    if (!composing(g).game.hud.draw(HudArt::BonusBox, 0, kBonusBoxX, 0)) unreachable_quirk("HUD: more elements than Scene capacity");
}

// Original: BlitHudGlyph. A 16x12 HUD glyph.
void blit_hud_glyph(Sim& g, u8 glyph, u16 at) { record_glyph(g, HudArt::Glyph, glyph, at); }

// Original: BlitHudDigit. A 16x11 digit.
void blit_hud_digit(Sim& g, u8 digit, u16 at) { record_glyph(g, HudArt::Digit, digit, at); }

// Original: BlitHudSpriteGlyph. Sprite frame F1h + (signed) index.
void blit_hud_sprite_glyph(Sim& g, u8 index, u16 at) { record_glyph(g, HudArt::SpriteGlyph, index, at); }

// Original: FormatDecimal32. The ten ASCII digits of high:low (repeated subtraction of the powers
// of ten).
Digits format_decimal32(u16 high, u16 low) {
    u32 v = static_cast<u32>(high) << 16 | low;
    Digits out{};
    for (std::size_t k = 0; k < out.size(); ++k) {
        const tables::PowerOfTen& p = tables::kPowersOfTen[out.size() - 1 - k];
        const u32 power = static_cast<u32>(p.high) << 16 | p.low;
        u8 digit = '0';
        while (v >= power) {
            v -= power;
            ++digit;
        }
        out[k] = digit;
    }
    return out;
}

// Original: DrawHudText. A space advances one glyph, a letter is sprite glyph (letter - 'A').
void draw_hud_text(Sim& g, std::string_view text, u16 at) {
    for (const char c : text) {
        if (c != ' ') blit_hud_sprite_glyph(g, static_cast<u8>(c - 'A'), at);
        at = static_cast<u16>(at + kGlyphAdvance);
    }
}

// Digits `first`..9 of `digits`, then the trailing glyph `last` is the caller's.
template <class Blit>
u16 draw_digits(Sim& g, const Digits& digits, std::size_t first, u16 at, Blit blit) {
    for (std::size_t k = first; k < digits.size(); ++k) {
        blit(g, digit_value(digits[k]), at);
        at = static_cast<u16>(at + kGlyphAdvance);
    }
    return at;
}

void copy_hud_to_shown(Sim& g) {
    if (!shown(g).game.hud.copy(composing(g).game.hud, 0, 0, kScreenWidth, kHudCopyRows))
        unreachable_quirk("HUD: more elements than Scene capacity");
}

}  // namespace

// Original: DrawStatusBarBackground. The HUD strip art; the HUD caches are invalidated so that
// update_hud redraws every field.
void draw_status_bar_background(Sim& g) {
    PresentState& ps = g.st.present;
    ps.hud_cache_score_high = kHudCacheInvalidWord;
    ps.hud_cache_lives = kHudCacheInvalidByte;
    ps.hud_cache_energy = kHudCacheInvalidByte;
    ps.hud_cache_bonus = kHudCacheInvalidByte;
    if (!composing(g).game.hud.draw(HudArt::Background, 0, 0, 0)) unreachable_quirk("HUD: more elements than Scene capacity");
    copy_hud_to_shown(g);
    publish_gameplay_scene(g);
}

// Original: UpdateHud. The extra lives, then each HUD field that differs from its cache: lives,
// score, hearts, BONUS letters. The strip is shown when anything was drawn.
void update_hud(Sim& g) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    if (s.per_life.outcome.respawn.running()) return;
    award_extra_lives(g);
    // HudDirtyCount: the glyphs and the BONUS box drawn below, a byte as in the original.
    u8 hud_dirty_count = 0;
    auto counted_glyph = [&hud_dirty_count](Sim& sim, u8 glyph, u16 at) {
        blit_hud_glyph(sim, glyph, at);
        hud_dirty_count = static_cast<u8>(hud_dirty_count + 1);
    };

    const u8 lives = s.game.lives;
    if (ps.hud_cache_lives != lives) {
        ps.hud_cache_lives = lives;
        // quirk: capped at 9 on the display (the cache holds the real count).
        counted_glyph(g, lives <= kLivesShownMax ? lives : kLivesShownMax, kLivesAt);
    }

    const u16 score_low = s.game.score_low;
    const u16 score_high = s.game.score_high;
    if (ps.hud_cache_score_low != score_low || ps.hud_cache_score_high != score_high) {
        ps.hud_cache_score_low = score_low;
        ps.hud_cache_score_high = score_high;
        // The six low digits and a fixed trailing 0.
        const u16 end = draw_digits(g, format_decimal32(score_high, score_low), kSixLowDigits, kScoreAt, counted_glyph);
        counted_glyph(g, 0, end);
    }

    const u8 energy = s.life.energy;
    if (ps.hud_cache_energy != energy) {
        ps.hud_cache_energy = energy;
        // A full pip per heart, then empty pips up to three.
        // quirk: the empty count is the byte 3 - Energy: above 3 hearts it wraps to 256 - (Energy - 3).
        u16 at = kHeartsAt;
        for (unsigned k = 0; k < energy; ++k) {
            counted_glyph(g, kGlyphHeartFull, at);
            at = static_cast<u16>(at + kGlyphAdvance);
        }
        for (u8 empty = static_cast<u8>(kHearts - energy); empty != 0; --empty) {
            counted_glyph(g, kGlyphHeartEmpty, at);
            at = static_cast<u16>(at + kGlyphAdvance);
        }
    }

    // The BONUS letters: the collected ones, or all five blinking while the bonus flash runs.
    u8 letters;
    bool redraw_letters = true;
    if (s.per_life.bonus.flash_timer != 0) {
        ps.hud_cache_bonus = kHudCacheInvalidByte;
        letters = (s.per_life.clock.sprite_pass_counter & 1) ? 0x1F : 0x00;
    } else {
        letters = s.game.bonus_letter_mask;
        if (ps.hud_cache_bonus == letters) redraw_letters = false;
        else ps.hud_cache_bonus = letters;
    }
    if (redraw_letters) {
        clear_bonus_letter_row(g);
        hud_dirty_count = static_cast<u8>(hud_dirty_count + 1);
        for (std::size_t k = 0; k < tables::kBonusLetterPositions.size(); ++k)
            if (letters & (1u << k)) counted_glyph(g, static_cast<u8>(kGlyphLetterB + k), tables::kBonusLetterPositions[k]);
    }

    if (hud_dirty_count != 0) {
        copy_hud_to_shown(g);
        publish_gameplay_scene(g);
    }
}

// Original: RenderTallyPercent. "LEVEL COMPLETED" and the percentage of the level's secrets and
// items found (100 for a level without any).
void render_tally_percent(Sim& g) {
    const LevelState& lv = g.st.level;
    draw_hud_text(g, tables::kTextLevelCompleted, kTallyCompletedTextAt);
    u16 percent = 100;
    const u16 total = static_cast<u16>(lv.secret_cell_total + lv.level_item_total);
    if (total != 0) {
        const u16 found = static_cast<u16>(lv.secret_cells_revealed + lv.level_items_collected);
        // quirk: the low byte of the found count times 100, in 16 bits (level.c RenderTallyPercent).
        percent = static_cast<u16>(static_cast<u16>((found & 0xFF) * 100) / total);
    }
    const Digits digits = format_decimal32(0, percent);
    // Three digits; a zero hundreds digit is not drawn (a percentage below 10 shows a leading 0).
    std::size_t first = kThreeLowDigits;
    if (digits[first] == '0') ++first;
    const u16 end = draw_digits(g, digits, first, kTallyPercentAt, blit_hud_digit);
    blit_hud_sprite_glyph(g, kSpriteGlyphPercent, end);
}

// Original: RenderTallyPanel. "SCORE", the score (six low digits and a trailing 0), then the
// percentage.
void render_tally_panel(Sim& g) {
    draw_hud_text(g, tables::kTextScore, kTallyScoreTextAt);
    const Digits digits = format_decimal32(g.st.game.score_high, g.st.game.score_low);
    const u16 end = draw_digits(g, digits, kSixLowDigits, kTallyScoreAt, blit_hud_digit);
    blit_hud_digit(g, 0, end);
    render_tally_percent(g);
}

}  // namespace pre2
