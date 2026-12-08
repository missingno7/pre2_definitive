// The sprite sheet: SPRITES.SQZ with the frame table of the program image (assets.md section 4).
#pragma once

#include <span>
#include <vector>

#include "assets/types.hpp"

namespace pre2::assets {

// One sprite frame, derived exactly as LoadSpriteSheet / ExpandSpriteFrames / BuildFrameOffsets do.
//
// pixels: width * height colour indices 0..15, row-major, top row first. Colour 0 is transparent:
// the original's coverage mask (block 0 of the expanded frame) is the OR of the four planes, i.e.
// "pixel != 0", so no separate mask is stored. The three draw passes of DrawSpriteObjects are then
//   NORMAL: pixels with colour != 0 replace the screen;
//   BLACK:  pixels with colour != 0 become colour 0 (blink silhouette);
//   WHITE:  pixels with colour != 0 become colour 15 (flash silhouette).
// Bits of the last byte of a row beyond `width` are zero in every shipped frame.
struct SpriteFrame {
    u8 width = 0;
    u8 height = 0;
    i8 hot_x = 0;   // FrameHotX as stored
    i8 hot_y = 0;   // FrameHotY after the load-time rewrite: (u8)(height - stored)
    std::vector<u8> pixels;

    // Bytes per row of one plane in the original data: ceil(width / 8).
    u8 row_bytes() const { return static_cast<u8>((width + 7) / 8); }

    // Draw offsets of DrawSpriteObjects (rendering.md 3.3): the frame's left edge is X - hot_x_for(mirror)
    // and its bottom is Y + hot_y (Y is the bottom anchor; top = bottom - height). For a mirrored draw the
    // hot X is sbyte(width - hot_x), computed in 8-bit arithmetic.
    i8 hot_x_for(bool mirror) const { return mirror ? static_cast<i8>(static_cast<u8>(width - static_cast<u8>(hot_x))) : hot_x; }

    u8 at(int x, int y) const { return pixels[static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)]; }
    // Pixel of a horizontally mirrored draw.
    u8 at_mirrored(int x, int y) const { return at(width - 1 - x, y); }
};

struct SpriteSheet {
    std::vector<SpriteFrame> frames;   // frame numbers 0..459 (the 13-bit frame word of an object)
    std::vector<u8> raw;               // SPRITES.SQZ as decoded: per frame four plane blocks (kept for expanded_bytes)

    // Bytes [offset, offset + count) of the sheet as the original holds it in memory after LoadSpriteSheet /
    // ExpandSpriteFrames: frames in table order, each a coverage-mask block (the OR of the four planes)
    // followed by its plane 0..3 blocks, every block ceil(width / 8) * height bytes. Bytes beyond the
    // expanded sheet are returned as 0. Empty when `raw` is empty (a sheet built without files).
    std::vector<u8> expanded_bytes(std::size_t offset, std::size_t count) const;

    std::size_t size() const { return frames.size(); }
    const SpriteFrame& operator[](std::size_t frame) const { return frames[frame]; }
};

// Decodes the frame pixels of SPRITES.SQZ using the frame table of the original program (embedded:
// exe_tables). Throws AssetError(Corrupt) when the decoded size is not the table's total.
SpriteSheet decode_sprite_sheet(std::span<const u8> decoded);

// Number of frames in the original table (460).
std::size_t sprite_frame_count();

}  // namespace pre2::assets
