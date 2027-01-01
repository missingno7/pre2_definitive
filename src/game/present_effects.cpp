// Record point effects at their layer in the original sprite order.
#include "game/present_internal.hpp"

namespace pre2::present_detail {

namespace {

constexpr int kFlakeFieldCellsPerLine = 40;

// Whether a point relative to the simulation's window (320x176, or the widescreen simulation's
// width_px x height_px) lies inside it: the routines plot only those.
bool inside_window(const GameState& s, int x, int y) {
    return x >= 0 && x < s.view.geo.width_px && y >= 0 && y < s.view.geo.height_px;
}

// A dot plotted now is drawn after the regular sprites the pass recorded so far. The widescreen
// margin sprites DrawSpriteObjects appends after its regular ones (present_sprites.cpp
// record_margin_sources) are not part of the original order.
SceneDot make_dot(const GameplayScene& gs, int x, int y, u8 colour, DotKind kind) {
    SceneDot d;
    d.x = static_cast<i16>(x);
    d.y = static_cast<i16>(y);
    d.or_colour = colour;
    d.kind = kind;
    std::size_t regular_sprites = gs.sprites.size();
    while (regular_sprites && gs.sprites[regular_sprites - 1].margin_only) --regular_sprites;
    d.before_sprite = static_cast<u16>(regular_sprites);
    return d;
}

void record_dot(GameplayScene& scene, int x, int y, u8 colour, DotKind kind) {
    push_or_trap(scene.dots, make_dot(scene, x, y, colour, kind), "point plot: more dots than Scene capacity");
}

}  // namespace

void record_effect_point(GameplayScene& scene, const GameState& s, const GameConfig& cfg,
                         int world_x, int world_y, u8 colour, DotKind kind) {
    const i16 x = wrap16(world_x - camera_px_x(s));
    // UpdateFireflies ignores the fine scroll. Rope dots subtract it as a signed byte.
    const int fine = kind == DotKind::Fly ? 0 : static_cast<i8>(s.per_life.follow.fine_scroll);
    const i16 y = wrap16(world_y - fine - s.camera.row_px());
    if (inside_window(s, x, y)) {
        record_dot(scene, x, y, colour, kind);
        return;
    }
    if (cfg.margin_sources != GameConfig::MarginSources::All) return;
    const int w = s.view.geo.width_px, h = s.view.geo.height_px;
    if (x < -kMarginReach || x >= w + kMarginReach || y < -kMarginReachY || y >= h + kMarginReachY) return;
    if (scene.surface != Surface::World || s.present.iris.kind == TransitionKind::Iris) return;
    SceneDot dot = make_dot(scene, x, y, colour, kind);
    dot.margin_only = true;
    scene.dots.push_back(dot);
}

// A flake: one pixel, or for a large flake three (the pixel and the two below it, the second one
// to the right). `phase` (0..3) places the pixel within its 8-pixel cell, right to left.
void record_snow_flake(GameplayScene& scene, u16 cell_offset, unsigned phase, bool large) {
    const int x = (cell_offset % kFlakeFieldCellsPerLine) * 8 + 6 - static_cast<int>(phase);
    const int y = cell_offset / kFlakeFieldCellsPerLine;
    record_dot(scene, x, y, 15, DotKind::Flake);
    if (!large) return;
    record_dot(scene, x, y + 1, 15, DotKind::Flake);
    record_dot(scene, x + 1, y + 1, 15, DotKind::Flake);
}

}  // namespace pre2::present_detail
