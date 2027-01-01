// Private declarations shared by the level module's translation units (level*.cpp, camera.cpp).
// Not part of the module interface: the public routines are in game/level.hpp.
#pragma once

#include "assets/level_records.hpp"
#include "core/int.hpp"
#include "game/present.hpp"

namespace pre2 {

struct Sim;

namespace level_detail {


// A count kept in a byte: 0 stands for 256 (the original's loops decrement before testing).
inline constexpr unsigned byte_count(u8 n) { return n == 0 ? 256u : n; }

// A stationary moving platform waits until ridden unless it is always moving or due to return.
inline bool moving_platform_waits(const assets::Platform& platform, const assets::MovingPlatform& motion) {
    return motion.cur_speed == 0 && static_cast<i8>(motion.target_speed()) >= 0 &&
           (platform.flags & (assets::kPlatformRidden | assets::kPlatformAlways)) == 0;
}

}  // namespace level_detail

// GetPlayerTile: the map cell of the player's feet.
u16 player_cell(const Sim& g);

// RestoreSceneryMap: the rising blocks back in their places (ResetLevelState).
void restore_rising_blocks(Sim& g);

}  // namespace pre2
