// The gameplay renderer: Scene + assets -> indexed picture. At 320 columns with the default
// options it is the original 320x200 picture (render_faithful); the options are presentation
// enhancements used by the presenter (render/presenter.hpp).
//
// The world-to-screen transform of an enhanced picture is quantized ONCE: the presentation camera
// arrives with its fraction, and every world position is placed by one rounding of its offset
// from that camera (present_round). The tile raster needs a whole-pixel camera: raster_camera
// gives the one for which a world point that does not move lands exactly on its tiles for every
// fraction of the camera, so tiles, sprites and points never drift against each other by a
// rounding of their own.
//
// The standalone renderer is stateless. A presenter can retain prepared layers
// for its immutable assets without changing the picture.
#pragma once

#include <cmath>
#include <span>
#include <vector>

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

// The one rounding of the enhanced presentation: a world offset from the presentation camera to
// a whole screen pixel, half up (far values are clamped; nothing that far is drawn).
inline int present_round(double v) {
    const double f = std::floor(v + 0.5);
    return f < -1.0e6 ? -1000000 : f > 1.0e6 ? 1000000 : static_cast<int>(f);
}

// The whole-pixel camera of the tile raster for presentation camera `c`: the C with
// present_round(W - c) == W - C for every integer world coordinate W (C = ceil(c - 1/2)). A
// sprite placed by present_round therefore sits on its tiles exactly when it does not move, and
// two positions with equal displacement land on the same pixel offset.
inline int raster_camera(double c) { return -present_round(-c); }

// How Scene::transition is drawn. Endpoint: the original edits of the published step; Off:
// not at all (the undisturbed image); Circle: everything outside a circle of radius `value`
// around the iris centre is cleared and the iris sprites are redrawn; Curtain: play-field
// columns farther than `value` from the centre are cleared; Bands: play-field rows within
// `value` of the top or bottom edge are cleared (the original's 176 rows mapped onto the play
// field's own rows).
enum class TransitionDraw : u8 { Endpoint, Off, Circle, Curtain, Bands };

struct GameplayRenderOptions {
    int width = kScreenWidth;   // even, >= 320
    BackdropPolicy backdrop = BackdropPolicy::Black;
    HudLayout hud = HudLayout::Anchored;
    // The presentation camera (top-left world pixel of the output's play field), with its
    // fraction. Unset: the scene's camera with the 320 window centred.
    bool camera_set = false;
    double camera_x = 0, camera_y = 0;
    // Sprites drawn at another world anchor (interpolation). Their foreground neighbourhood is
    // regenerated over the whole view and the recorded foreground requests are not replayed
    // while any sprite has one (unless `interpolating`).
    std::span<const SpritePosition> positions;
    // The presentation interpolates (set for every picture of it, also at alpha 0 and 1, cuts and
    // transitions). The foreground over the sprites then follows ONE rule in every picture: the
    // DrawForegroundOverSprites neighbourhood of every listed sprite is regenerated from the map
    // (tile flag 40h) at the sprite's presented place, everywhere in the picture, whether or not
    // any sprite has a position of its own in this picture; the recorded requests are never
    // replayed. Unset: the original's own requests (replayed, or regenerated when `positions`
    // is not empty).
    bool interpolating = false;
    TransitionDraw transition = TransitionDraw::Endpoint;
    double transition_value = 0;
    bool decoded_sprites = false;  // The faithful control always uses byte passes.
};

// The world pixel shown at the play field's top-left corner (the tile raster's camera): the
// options' camera through raster_camera, or the scene's camera with the 320 window centred.
struct RasterOrigin {
    int x = 0, y = 0;
};
RasterOrigin gameplay_raster(const GameplayScene& g, const GameplayRenderOptions& options);

// Where render_gameplay puts a sprite of the scene (for overlays and tests): its cel's top-left,
// the screen pixel of its record position (the anchor) and the cel's size. Screen-space sprites
// keep their recorded place.
struct SpritePlacement {
    std::size_t index = 0;    // in scene.game.sprites
    int x = 0, y = 0;         // cel top-left
    int anchor_x = 0, anchor_y = 0;
    int w = 0, h = 0;
    bool moved = false;       // placed from an interpolated anchor
};
void gameplay_placements(const Scene& scene, const RenderAssets& assets, const GameplayRenderOptions& options, std::vector<SpritePlacement>& out);

// One presenter's reusable palette indices. The backdrop depends on the
// level and layout, never on camera position, palette or animation phase.
struct GameplayLayers {
    // Optional source address per visible pixel. -1 leaves the original intact.
    int mapped_level = -1;
    std::vector<int> addresses;
    std::vector<u8> coverage;
    std::array<u32, 256> colours{};
    const assets::LevelAssets* level = nullptr;
    BackdropPolicy policy = BackdropPolicy::Black;
    assets::IndexedImage backdrop;
    HudStrip strip;
    HudLayout layout = HudLayout::None;
    std::vector<u8> hud;
};

// width x 200 picture of a gameplay scene (play field rows 0..175, HUD strip rows 176..199).
void render_gameplay(const Scene& scene, const RenderAssets& assets, const GameplayRenderOptions& options, IndexedFrame& out,
                     GameplayLayers* layers = nullptr);

// The original 320x200 picture of any scene.
void render_faithful(const Scene& scene, const RenderAssets& assets, IndexedFrame& out);

}  // namespace pre2::render
