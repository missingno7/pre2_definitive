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

}  // namespace pre2::render
