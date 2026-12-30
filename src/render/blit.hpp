// The original's sprite blitter and HUD art, shared by the gameplay renderer (faithful.cpp) and
// the screen renderer (screens.cpp). Port of pre2_recon native/enh_render.c (bits, pass, sprite,
// hud_pixel; commit 314aa21537ec5cef08722405405d7ef663025fdd): the byte-mask blitter of
// DrawSpriteObjects with all its quirks (blink clear, flash, the shifted carry fringe, the
// clipped flash's clear and four white passes, the mirrored traversal, the 16-bit source wrap)
// and the HUD art offsets of c/level.c. Internal to src/render.
#pragma once

#include <cstddef>

#include "core/int.hpp"
#include "game/scene.hpp"
#include "render/assets.hpp"

namespace pre2::render {

// The picture being drawn: `width` x `height` palette indices, row-major.
struct Canvas {
    u8* px;
    int width;
    int height;
    u8& at(int x, int y) { return px[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)]; }
    // Colour 0 over rows [y0, y1) and columns [x0, x1), clipped to the picture.
    void fill_rows(int y0, int y1, int x0, int x1);
};

// x / d rounded toward minus infinity (d > 0).
inline int floor_div(int x, int d) { return x >= 0 ? x / d : -((-x + d - 1) / d); }

// One sprite frame as the blitter reads it: rows of `row` mask bytes (bit 7 the leftmost pixel),
// the mask block followed by the four colour planes.
struct Cel {
    const SpriteSource* source;
    std::size_t frame;
    int w, h, row;
    u8 byte(u16 offset) const { return source->byte(frame, offset); }
};

// The cel of sprite frame `frame`; false when the sheet has no such frame.
bool cel_for(const RenderAssets& assets, u16 frame, Cel& out);

// draw_object's clipping and the plane passes of one sprite with its top-left at (x, y); the
// drawable area is columns 0..width-1 and rows 0..height-1 (the play field).
void draw_sprite(const SceneSprite& sprite, const Cel& cel, int x, int y, int width, int height, Canvas& canvas);

// Draw decoded indices where they describe the exact pass. False leaves the
// canvas untouched so the caller can use the byte blitter for exceptional reads.
bool draw_indexed(const SceneSprite& sprite, const Cel& cel, const assets::SpriteSheet& sheet,
                  int x, int y, int height, Canvas& canvas);

// Pixel (x, y) of an opaque HUD art draw, relative to the art's origin (0 outside it).
u8 hud_pixel(const RenderAssets& assets, HudArt art, u8 index, int x, int y);

}  // namespace pre2::render
