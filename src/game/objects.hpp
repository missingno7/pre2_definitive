// Objects: UpdateObjects, the entity list and the child handlers, spawners, culling, the pool
// allocators and the child scripts (recon c/objects.c, MODULE3 cs:6822..8294 without the boss,
// level-5 and level-9 routines; entities.md, enemies.md). Owner W2-2.
// Only the routines other modules or the runtime call are declared; docs/ROUTINE_MAP.md lists all.
#pragma once

#include "core/int.hpp"

namespace pre2 {

struct Sim;

// UpdateObjects (cs:6822): boss::update_boss_fight while BossState != FFh, the level-5 and
// level-9 sequences on their levels, the 12 child slots (ChildHandlerTable), then the entity
// list (EntityHandlerTable) up to the end stride. The recon's boundary statuses are traps here:
// the original's DIV overflow (INT 0) and its endless scans (stride 0, script-key miss) are not
// reachable with the shipped data.
void update_objects(Sim& g);

// SkipScriptToMarker (cs:80CB): child slot `child` (0..11, slot 11 + child): script index moves
// past the next 7D00h word of kChildScripts.
void skip_script_to_marker(Sim& g, unsigned child);

// DrainPlayerEnergy (cs:824D): EnergyPieces -1; on wrap EnergyPieces = 5 and Energy -1, and a
// negative Energy calls player::trigger_player_respawn_core. Then one burst particle at the
// player (EffectOrigin = PlayerX, PlayerY - 30h; EffectFrame 2046h; seeds +-30h / FF80h).
void drain_player_energy(Sim& g);

// SpawnDriftParticle (cs:6CA7): first free particle slot (23..54): frame 1CAh at (C8h, 58h),
// blink 0, life 84h, link kNone, vel_x = -8 * (NextWindRandom & 0Fh), vel_y 0. Pool full: none.
void spawn_drift_particle(Sim& g);

// SpawnFallingParticle (cs:6CF1): first free particle slot: frame 1CBh at
// ((NextWindRandom & 7Fh) - 10h, 0), blink 0, life 42h, link kNone, vel_x 0, vel_y 0.
void spawn_falling_particle(Sim& g);

}  // namespace pre2
