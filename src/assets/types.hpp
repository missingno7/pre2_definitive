// Common decoded-image vocabulary of the asset layer.
#pragma once

#include <definitive/bitmap.hpp>
#include <span>
#include <vector>

#include "core/int.hpp"

namespace pre2::assets {

// One VGA DAC entry, components 0..63 exactly as stored in the files / program tables.
struct Rgb6 {
    u8 r = 0, g = 0, b = 0;
    friend bool operator==(const Rgb6&, const Rgb6&) = default;
};

// A palette of 16 or 256 entries (empty when the picture carries none).
using Palette = std::vector<Rgb6>;

// `count` RGB triples of 6-bit components -> Palette.
Palette palette_from_dac(std::span<const u8> bytes, std::size_t count);

// A decoded picture: one byte per pixel (colour index), row-major, top row first.
using IndexedImage = def::IndexedBitmap;

// A full-screen picture with the palette that goes with it (may be empty: see each decoder).
struct Picture {
    IndexedImage image;
    Palette palette;
};

// A 16x16 tile, 16 colours, row-major (index = y * 16 + x). Colour 0 is what the original treats as
// transparent when the tile is classified (see level.hpp, TileClass).
using Tile16 = def::IndexedTile<16>;

}  // namespace pre2::assets
