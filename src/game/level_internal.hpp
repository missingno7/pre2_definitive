// Private declarations shared by the level module's translation units (level*.cpp, camera.cpp).
// Not part of the module interface: the public routines are in game/level.hpp.
#pragma once

#include "core/int.hpp"
#include "game/scene.hpp"

namespace pre2 {

struct Sim;

// GetPlayerTile (cs:549A): DH = (PlayerY sar 4) low byte, DL = (PlayerX sar 4) low byte.
u16 get_player_tile(const Sim& g);

// RestoreSceneryMap (cs:52D2): the pristine bank back into the map (ResetLevelState).
void restore_scenery_map(Sim& g);

// ---- presentation records expected from present (W2-5b; game/scene.hpp contract) ---------------
// Declared here until game/present.hpp provides them (reported to the integrator); the level
// module calls them at the original points and never implements them.

// Identity rules (a), (b), (c): the generation of render slot `slot` changes (handed out, freed,
// owner changed).
void bump_slot_generation(Sim& g, unsigned slot);

// Identity rule (d): every render slot gets a new generation (ResetRenderSlots, LoadLevel).
void bump_all_slot_generations(Sim& g);

// Map cell `cell` (row << 8 | col) received a different tile: the next published MapSnapshot
// copies its row.
void note_map_cell_changed(Sim& g, u16 cell);

// A camera cut: the first World image composed into each of the two images after it carries
// `cut` (TryCaveTrigger: CameraCut::Room).
void note_camera_cut(Sim& g, CameraCut cut);

// LoadLevel finished: level_epoch + 1, a new MapSnapshot of the whole map, the tile-paint grid
// invalidated, CameraCut::Level for the next World image of each image.
void note_level_loaded(Sim& g);

}  // namespace pre2
