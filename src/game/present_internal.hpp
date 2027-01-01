// Private declarations shared by the present module's translation units (present_*.cpp).
// Not part of the module interface: the public routines are in game/present.hpp.
#pragma once

#include "core/int.hpp"
#include "core/trap.hpp"
#include "game/present_state.hpp"
#include "game/scene.hpp"
#include "game/sim.hpp"

namespace pre2::present_detail {

// A map cell: row * 256 + column (the map is 256 columns wide). Cell arithmetic wraps at 16 bits,
// as the original's does: a step left of column 0 lands on column 255 of the row above.
constexpr u8 cell_column(u16 cell) { return static_cast<u8>(cell); }
constexpr u8 cell_row(u16 cell) { return static_cast<u8>(cell >> 8); }
constexpr u16 make_cell(u8 row, u8 column) { return static_cast<u16>(row << 8 | column); }
constexpr int kMapColumns = 256;

// A Scene list append whose capacity is a proven maximum (scene.hpp): exceeding it means a
// reachability assumption is wrong.
template <class List, class T>
void push_or_trap(List& list, const T& v, const char* what) {
    if (!list.push_back(v)) unreachable_quirk(what);
}

// Original: BlitTileCell. The paint ring cell (ring_row, ring_col) receives for `tile`, by its
// class: 0 the tile; 1 the backdrop (RestoreTileBackdrop); 2 and above the backdrop, then the tile
// over it.
void blit_tile_cell(Sim& g, unsigned ring_row, unsigned ring_col, u8 tile);

void record_effect_point(GameplayScene& scene, const GameState& s, const GameConfig& cfg,
                         int world_x, int world_y, u8 colour, DotKind kind);
void record_snow_flake(GameplayScene& scene, u16 cell_offset, unsigned phase, bool large);

// The newest map snapshot, refreshed from the live map (build_world_scene).
std::shared_ptr<const MapSnapshot> refresh_map_snapshot(Sim& g);

// The widescreen simulation's exit / game-over stage (view.hpp view_stage): the scene
// becomes the authored 320 window of a camera moved `offset_x` pixels right (sprites and dots keep
// their world places; the tile paints are dropped: the map draws the window).
void reframe_scene(Sim& g, int offset_x);

}  // namespace pre2::present_detail
