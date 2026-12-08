// Boss fight, level-5 sequence and level-9 script (recon c/objects.c cs:6ADD..757A and
// cs:8182..81B4, c/effects.c ComputeBossPose / PlaceBossParts / FindBossJointOffset; bosses.md).
// Owner W2-3. All three entries are called by objects::update_objects only.
#pragma once

namespace pre2 {

struct Sim;

// UpdateBossFight (cs:70D7): gauge sprites (SetGaugeSprites: a nonzero count calls
// sound activate_resource_slot(g, 0Dh) every frame; it acts once, the slot then being active),
// movement and tile clamp, the state machine over
// live.boss.boss_state, the animation op (PlaceBossParts: boss_pose and render slots 103..107,
// Boss*PartSlot) and CheckBossHits. Called while BossState != FFh.
void update_boss_fight(Sim& g);

// UpdateLevel5Sequence (cs:6D34): the five L5 projectiles and their mirrors in slots 98..102,
// the phase timers, the part poses in slots 103..107 and the hit tests against the player.
void update_level5_sequence(Sim& g);

// RunLevel9Script (cs:6ADD): one command group of the level-9 bytecode (Level9ScriptPtr,
// Level9Schedule), the panel and sparkles, the hit window against thrown weapons.
void run_level9_script(Sim& g);

}  // namespace pre2
