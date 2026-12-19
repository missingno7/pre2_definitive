// The three bosses (bosses.md): the gorilla of levels 2 and 8, the tree of level 5 and the
// minotaur of level 9. objects::update_objects calls each once per frame on its levels.
#pragma once

namespace pre2 {

struct Sim;

// The gorilla (Original: UpdateBossFight), while BossState is not kBossInactive: its gauge,
// motion, state machine, animation, pose in render slots 103..107, and the player's weapon hits.
void update_boss_fight(Sim& g);

// The tree (Original: UpdateLevel5Sequence): its gauge, the five falling leaves (shown in render
// slots 98..102), the parts' poses in slots 103..107, the contacts with the player and the weapon
// hits. Runs while the hero is in its arena and the tree is not beaten (update_objects).
void update_level5_sequence(Sim& g);

// The hero enters the tree's arena (the tower's cave record; TryCaveTrigger level 5): the fight
// starts from its first phase, five hits to go, the parts in their first poses, and the platform
// slots 91..96 emptied by the original's fill.
void start_tree_fight(Sim& g);

// The minotaur (Original: RunLevel9Script): one frame of its panel script and schedule, its gauge,
// the hazards the script drops and the weapon hits on its window.
void run_level9_script(Sim& g);

}  // namespace pre2
