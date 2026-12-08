// The faithful gameplay renderer: Scene + assets -> the original 320x200 indexed picture.
//
// A pure function of its arguments: no statics, no caches, nothing outside `out` is written.
// Gameplay scenes only; a Screen scene (front end, not implemented yet) and an empty scene
// render as colour 0.
#pragma once

#include "game/scene.hpp"
#include "render/assets.hpp"
#include "render/frame.hpp"

namespace pre2::render {

// What lies beyond the 320-pixel backdrop picture when the output is wider (presentation only;
// levels whose picture joins seamlessly repeat it regardless).
enum class BackdropPolicy : u8 { Black, Mirror, Stretch };

struct GameplayRenderOptions {
    int width = kScreenWidth;   // >= 320: the play field is widened symmetrically around the
                                // simulation camera; only 320 is the original picture
    BackdropPolicy backdrop = BackdropPolicy::Black;
};

// width x 200 picture of a gameplay scene (play field rows 0..175, HUD strip rows 176..199).
void render_gameplay(const Scene& scene, const RenderAssets& assets, const GameplayRenderOptions& options, IndexedFrame& out);

// The original 320x200 picture of any scene.
void render_faithful(const Scene& scene, const RenderAssets& assets, IndexedFrame& out);

}  // namespace pre2::render
