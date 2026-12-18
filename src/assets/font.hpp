// ALLFONTS.SQZ: the text font and the HUD graphics (assets.md section 8; c/level.c HUD routines).
// All images are 16-colour indexed (the palette is the current level palette); colour 0 is drawn
// like any other colour (the original copies these graphics, it does not mask them).
#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "assets/types.hpp"

namespace pre2::assets {

// Where the HUD art lies in ALLFONTS.SQZ (c/level.c HUD_STRIP_SRC, HUD_BONUS_SRC, HUD_GLYPH_BASE,
// HUD_DIGIT_BASE): blocks of four colour planes, one after the other.
inline constexpr std::size_t kHudStripOffset = 0x07B0;   // the 320x23 strip, 40-byte rows
inline constexpr std::size_t kHudBonusOffset = 0x07D1;   // the BONUS box: the strip from column 264
inline constexpr std::size_t kHudGlyphOffset = 0x1610;   // 17 glyphs of 16x12
inline constexpr std::size_t kHudDigitOffset = 0x1C70;   // 10 digits of 16x11

struct FontSheet {
    // 41 glyphs of 8x12, in the original glyph order: 0..9 = '0'..'9', 10 = '!', 11 = '?', 12 = ',',
    // 13 = '&' shape, 14 = '.', 15..40 = 'A'..'Z'. DrawFontChar maps a character c to glyph
    // g = c - '0' (minus 2 more above 9); see glyph_for_char().
    std::vector<IndexedImage> glyphs;
    IndexedImage hud_strip;                 // 320x23 status bar background (DrawStatusBarBackground)
    std::vector<IndexedImage> hud_glyphs;   // 17 of 16x12: 0..9 digits, 10/11 energy pips, 12..16 BONUS letters (BlitHudGlyph)
    std::vector<IndexedImage> hud_digits;   // 10 of 16x11: the score / counter digits (BlitHudDigit)

    // The decoded file as is (10528 bytes). The front end's map screens build shifted tables from bytes
    // 0x1FE0..0x2A80 of the font segment (RunCallbackMapScreen reads 384 bytes past the end: treat as 0).
    std::vector<u8> raw;
};

FontSheet decode_font_sheet(std::span<const u8> decoded);

// DrawFontChar's character mapping (8-bit arithmetic as in the original): the glyph index for `c`,
// or -1 for a space (the cell is cleared) and for characters that index outside the glyph area.
// ':' and ';' select the glyphs of '8' and '9' (quirk, assets.md 8).
int glyph_for_char(u8 c);

}  // namespace pre2::assets
