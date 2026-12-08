// Private declarations shared by the present module's translation units (present_*.cpp).
// Not part of the module interface: the public routines are in game/present.hpp.
#pragma once

#include "core/int.hpp"
#include "core/trap.hpp"
#include "game/present_state.hpp"
#include "game/scene.hpp"
#include "game/sim.hpp"

namespace pre2::present_detail {

inline PresentImage& composing(Sim& g) { return g.st.present.images[g.st.present.composing]; }
inline PresentImage& shown(Sim& g) { return g.st.present.images[g.st.present.composing ^ 1u]; }

// A Scene list append whose capacity is a proven maximum (scene.hpp): exceeding it means a
// reachability assumption is wrong.
template <class List, class T>
void push_or_trap(List& list, const T& v, const char* what) {
    if (!list.push_back(v)) unreachable_quirk(what);
}

// BlitTileCell (cs:3100) at ring position (ring_row, ring_col): the paint the cell receives
// (class 0: the tile; class 1: RestoreTileBackdrop; class >= 2: the backdrop, then the tile).
void blit_tile_cell(Sim& g, unsigned ring_row, unsigned ring_col, u8 tile);

// Start an empty Cleared image in `img` (ClearDrawPage, SetLevelVideoMode, ClearDisplayPage).
void start_cleared_image(PresentImage& img);

// The newest map snapshot, refreshed from the live map (copy_ring_window_to_page).
std::shared_ptr<const MapSnapshot> refresh_map_snapshot(Sim& g);

// The widescreen simulation's exit / game-over stage (view.hpp view_stage): the composing image
// becomes the authored 320 window of a camera moved `dx` pixels right (sprites and dots keep
// their world places; the tile paints are dropped: the map draws the window).
void reframe_composing_image(Sim& g, int dx);

}  // namespace pre2::present_detail
