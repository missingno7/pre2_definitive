// Private declarations shared by the level module's translation units (level*.cpp, camera.cpp).
// Not part of the module interface: the public routines are in game/level.hpp.
#pragma once

#include "core/int.hpp"
#include "game/present.hpp"

namespace pre2 {

struct Sim;

// GetPlayerTile (cs:549A): DH = (PlayerY sar 4) low byte, DL = (PlayerX sar 4) low byte.
u16 get_player_tile(const Sim& g);

// RestoreSceneryMap (cs:52D2): the pristine bank back into the map (ResetLevelState).
void restore_scenery_map(Sim& g);

}  // namespace pre2
