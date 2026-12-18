// Creatures: the per-frame update of the level's spawners and the creatures they place
// (UpdateObjects), their animation scripts and the creature-side helpers the bosses and the
// hit code call (recon c/objects.c without the boss, level-5 and level-9 routines; entities.md,
// enemies.md). Only the routines other modules or the runtime call are declared;
// docs/ROUTINE_MAP.md lists all.
#pragma once

#include "core/int.hpp"

namespace pre2 {

struct Sim;

// One frame of the level's objects: the gorilla fight while it runs, the tree sequence on level
// 5 and the minotaur script on level 9, then every live creature in record order, then every
// spawner in list order. The reconstruction's boundary statuses are traps here: its divide
// overflow and its endless scans (a spawner stride of 0, a script key that is never found) are
// not reachable with the shipped data. Original: UpdateObjects.
void update_objects(Sim& g);

// Creature `c` (0..11, render slot 11 + c) starts its death animation: its script jumps past the
// next death marker (0x7D00) of kCreatureScripts. Original: SkipScriptToMarker.
void start_death_animation(Sim& g, unsigned c);

// The player loses one energy piece; past the last piece of a heart a heart goes (pieces 5
// again), and with no heart left kill_player. Then one bone (a burst particle,
// frame 0x2046) flies up from 48 px above the player, to the left on odd piece counts.
// Original: DrainPlayerEnergy.
void drain_player_energy(Sim& g);

// Level 9, the minotaur's rock: the first free burst particle becomes frame 0x1CA at (200, 88),
// drifting left at a random (NextWindRandom & 0x0F) / 2 px per frame for 132 frames. Pool full:
// none. Original: SpawnDriftParticle.
void spawn_drifting_rock(Sim& g);

// Level 9, a falling chandelier: the first free burst particle becomes frame 0x1CB at the top,
// X = (NextWindRandom & 0x7F) - 16, at rest for 66 frames. Pool full: none. Original:
// SpawnFallingParticle.
void spawn_falling_chandelier(Sim& g);

}  // namespace pre2
