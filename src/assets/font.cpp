#include "assets/font.hpp"

#include <string>

#include "assets/error.hpp"

namespace pre2::assets {

namespace {

constexpr std::size_t kFileSize = 10528;
constexpr std::size_t kGlyphBase = 0, kGlyphSize = 48, kGlyphCount = 41;           // 8x12, plane-major
constexpr std::size_t kStripBase = 0x07B0;   // HUD_STRIP_SRC: four planes of 40 x 23
constexpr std::size_t kHudGlyphBase = 0x1610, kHudGlyphSize = 96, kHudGlyphCount = 17;   // 16x12
constexpr std::size_t kHudDigitBase = 0x1C70, kHudDigitSize = 88, kHudDigitCount = 10;   // 16x11

// A block of four planes, each `rows` rows of `row_bytes` bytes, at `at`.
IndexedImage block(std::span<const u8> d, std::size_t at, int width, int rows) {
    const std::size_t row_bytes = static_cast<std::size_t>(width) / 8;
    const std::size_t plane = row_bytes * static_cast<std::size_t>(rows);
    IndexedImage img;
    img.width = width;
    img.height = rows;
    img.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(rows));
    const u8* planes[4] = {d.data() + at, d.data() + at + plane, d.data() + at + 2 * plane, d.data() + at + 3 * plane};
    planar_to_indexed(planes, width, rows, static_cast<int>(row_bytes), img.pixels.data());
    return img;
}

}  // namespace

FontSheet decode_font_sheet(std::span<const u8> d) {
    if (d.size() < kFileSize) {
        throw AssetError(AssetError::Kind::Corrupt, "ALLFONTS.SQZ", "decoded size " + std::to_string(d.size()));
    }
    FontSheet f;
    for (std::size_t g = 0; g < kGlyphCount; ++g) f.glyphs.push_back(block(d, kGlyphBase + g * kGlyphSize, 8, 12));
    // The strip's four planes are 920 bytes apart: a 320x23 picture with 40-byte rows.
    f.hud_strip = block(d, kStripBase, 320, 23);
    for (std::size_t g = 0; g < kHudGlyphCount; ++g) f.hud_glyphs.push_back(block(d, kHudGlyphBase + g * kHudGlyphSize, 16, 12));
    for (std::size_t g = 0; g < kHudDigitCount; ++g) f.hud_digits.push_back(block(d, kHudDigitBase + g * kHudDigitSize, 16, 11));
    f.raw.assign(d.begin(), d.end());
    return f;
}

int glyph_for_char(u8 c) {
    if (c == 0x20) return -1;
    u8 g = static_cast<u8>(c - 0x30);
    if (g > 9) g = static_cast<u8>(g - 2);
    return g < kGlyphCount ? static_cast<int>(g) : -1;
}

}  // namespace pre2::assets
