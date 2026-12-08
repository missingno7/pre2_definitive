// The gameplay renderer: Scene + assets -> indexed picture. At 320 columns with the default
// options it is the original 320x200 picture (render_faithful); the options are presentation
// enhancements used by the presenter (render/presenter.hpp).
//
// A pure function of its arguments: no statics, no caches, nothing outside `out` is written.
#pragma once

#include <span>

#include "game/scene.hpp"
#include "render/assets.hpp"
#include "render/frame.hpp"

namespace pre2::render {

// What lies beyond the 320-pixel backdrop picture when the output is wider (presentation only;
// levels whose picture joins seamlessly repeat it regardless).
enum class BackdropPolicy : u8 { Black, Mirror, Stretch };

// Where the HUD strip goes in a wider output (docs/REUSE.md 1.9). Anchored moves whole fields:
// lives keeps the left corner, the score stays centred, energy and BONUS keep the right corner;
// the gaps show the strip's plain frame pattern. None: no HUD, the play field fills 200 rows.
enum class HudLayout : u8 { None, Left, Centre, Right, Anchored };

// A presentation world anchor for the sprite of identity `id` (interpolation).
struct SpritePosition {
    u32 id = 0;
    double x = 0, y = 0;
};

// How Scene::transition is drawn. Endpoint: the original edits of the published step; Off:
// not at all (the undisturbed image); Circle: everything outside a circle of radius `value`
// around the iris centre is cleared and the iris sprites are redrawn; Curtain: play-field
// columns farther than `value` from the centre are cleared; Bands: play-field rows within
// `value` of the top or bottom edge are cleared.
enum class TransitionDraw : u8 { Endpoint, Off, Circle, Curtain, Bands };

struct GameplayRenderOptions {
    int width = kScreenWidth;   // even, >= 320
    BackdropPolicy backdrop = BackdropPolicy::Black;
    HudLayout hud = HudLayout::Anchored;
    // The presentation camera (top-left world pixel of the output's play field). Unset: the
    // scene's camera with the 320 window centred.
    bool camera_set = false;
    int camera_x = 0, camera_y = 0;
    // Sprites drawn at another world anchor (their foreground neighbourhood is regenerated over
    // the whole view, and the recorded foreground requests are not replayed).
    std::span<const SpritePosition> positions;
    TransitionDraw transition = TransitionDraw::Endpoint;
    double transition_value = 0;
};

// width x 200 picture of a gameplay scene (play field rows 0..175, HUD strip rows 176..199).
void render_gameplay(const Scene& scene, const RenderAssets& assets, const GameplayRenderOptions& options, IndexedFrame& out);

// The original 320x200 picture of any scene.
void render_faithful(const Scene& scene, const RenderAssets& assets, IndexedFrame& out);

}  // namespace pre2::render
