// Private declarations of the boss module (boss.cpp, boss_pose.cpp, boss_level5.cpp,
// boss_level9.cpp). Not for other modules.
#pragma once

#include "core/int.hpp"

namespace pre2 {

struct Sim;

// ---- provided by the present module (W2-5b); declared here until present.hpp declares them -----

// Scene identity rule (a)/(b) of game/scene.hpp: the generation of render slot `slot` (0..115)
// is incremented.
void bump_slot_generation(Sim& g, unsigned slot);

// DrawLevel9Panel's picture (game/scene.hpp "tiles"): the composing image's paint cells
// c = 12..17, r = 0..6 become {valid, map tile at column 20 + 6 * glyph + c - 12, row r, class 0}.
void record_level9_panel(Sim& g, u8 glyph);

namespace boss_detail {

// Frame word write of render slot `slot` with the scene identity rules: a write that turns a
// free slot (FFFFh) into a frame, or a frame into FFFFh, bumps the slot generation.
void set_slot_frame(Sim& g, unsigned slot, u16 frame);

// SetGaugeSprites (cs:7585): `count` gauge sprites (capped at 8) in slots 108..115, the rest
// free; a nonzero count first calls sound activate_resource_slot(0Dh).
void set_gauge_sprites(Sim& g, u16 count);

// PlaceBossParts (cs:93B2): ComputeBossPose for BossOpTable entry `op`, then the five pose
// triples to render slots 103..107 and the Strike / Guard / Weak part slots.
void place_boss_parts(Sim& g, u8 op);

// The defeat debris (UpdateBossFight loc_7491, UpdateLevel5Sequence after loc_7001):
// SpawnFourDebrisParticles at the effect origin O, O + (20h, 20h), then -40h in X, then -20h in
// X and -40h in Y; then the key particle, frame 63h, zero seeds.
void spawn_defeat_debris(Sim& g);

}  // namespace boss_detail
}  // namespace pre2
