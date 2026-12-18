// Private declarations shared by the level module's translation units (level*.cpp, camera.cpp).
// Not part of the module interface: the public routines are in game/level.hpp.
#pragma once

#include "core/int.hpp"
#include "game/present.hpp"

namespace pre2 {

struct Sim;

namespace level_detail {

// The tile (16 pixels) a position in pixels lies in; the position is read as signed.
inline constexpr i16 tile_of(i16 pixel) { return pixel >> 4; }

// The map cell (row * 256 + column) of a pixel position. Row and column are taken modulo 256, as
// the original assembles the cell from two bytes.
inline constexpr u16 cell_at(i16 x, i16 y) {
    return static_cast<u16>((tile_of(y) & 0xFF) << 8 | (tile_of(x) & 0xFF));
}

// The cells next to `cell` in the map, which wraps at its ends (64K cells).
inline constexpr u16 cell_below(u16 cell) { return static_cast<u16>(cell + 256); }

// A count kept in a byte: 0 stands for 256 (the original's loops decrement before testing).
inline constexpr unsigned byte_count(u8 n) { return n == 0 ? 256u : n; }

}  // namespace level_detail

// GetPlayerTile: the map cell of the player's feet.
u16 player_cell(const Sim& g);

// RestoreSceneryMap: the rising blocks back in their places (ResetLevelState).
void restore_rising_blocks(Sim& g);

}  // namespace pre2
