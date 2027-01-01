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
struct PackRaster;
void render_screen(const Scene& scene, const RenderAssets& assets, IndexedFrame& out, PackRaster* pack = nullptr, bool hud = true);

// The map fills the width. The motif fills the sides around the classic caption area.
enum class ScrollLayers : u8 { All, Background };
// The map can include its next source column so fractional sampling also covers the entering edge.
bool render_scroll(const Scene& scene, const RenderAssets& assets, int width, ScrollLayers layers,
                   IndexedFrame& out, PackRaster* pack = nullptr, int map_offset = 0, bool map_extra_column = false);
u8 caption_pixel(const assets::GameAssets& art, unsigned glyph, int x, int y);

}  // namespace pre2::render
