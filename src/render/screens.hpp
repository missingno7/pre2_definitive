// The screen renderer: a Screen scene (game/scene_screens.hpp) + the decoded assets -> the
// original picture. A pure function: no statics, no caches, integer arithmetic only, nothing
// outside `out` is written.
#pragma once

#include "game/scene.hpp"
#include "render/assets.hpp"
#include "render/frame.hpp"

namespace pre2::render {

// The picture of a Screen scene: 320x200 (pixel aspect 5:6, shown 4:3) for every kind but
// IntroPicture, which is 640x480 (square pixels). Needs assets.game; IntroScene and GameOver
// also assets.sprites (their sprite pass). A scene that is not a Screen renders as colour 0.
void render_screen(const Scene& scene, const RenderAssets& assets, IndexedFrame& out);

// Which part of a MODE / ENTER CODE picture to draw: the scrolling MOTIF background (colour bits
// 0-1) with or without the text over it (colour bits 2-3). The world map has one layer.
enum class RingLayers : u8 { All, Background };

// A Ring screen (the world map, MODE, ENTER CODE) drawn `width` columns wide, for a widescreen
// presentation; presentation only. The original shows these screens through a 312-column window
// on a display ring; the scene says where that window is and the content beyond it is known:
//  - World map: the window shows MAP.SQZ (640 columns, the stage marker stamped) one row up,
//    with its right edge at map column MapScrollX - 8, the column being revealed. The wide
//    picture keeps that edge at its own right edge and shows more of the map to the left.
//  - MODE / ENTER CODE: the original feeds the background that leaves the window on one side
//    back in on the other, so it is MOTIF.SQZ repeated (RingView::motif_x / motif_y give the
//    phase). The wide picture continues that pattern on both sides of the original 312
//    columns, which sit in the middle with their text.
// The original window's columns are exactly the original picture's. False (and `out`
// untouched): the scene is not a Ring screen with a ring, or width is not above 320.
bool render_ring_wide(const Scene& scene, const RenderAssets& assets, int width, RingLayers layers, IndexedFrame& out);

}  // namespace pre2::render
