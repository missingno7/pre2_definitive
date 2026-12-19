// The sixteen levels (level-progression.md 3). A level is its id 0..15, loaded from LEVEL1..9 and
// LEVELA..LEVELG; the player sees levels 0..9 as the stages 1..10 of the world map, and reaches
// the others from them: three bonus rooms (10..12), the second parts of two stages (13 and 15)
// and the final run (14). The ids the game's rules single out are named here by what is there.
#pragma once

#include "core/int.hpp"

namespace pre2 {

inline constexpr u8 kLevelGorilla = 2;          // the gorilla; the stage goes on in kLevelGorillaPart2
inline constexpr u8 kLevelNightForest = 3;      // a forest by night: its broken walls have rubble of their own
inline constexpr u8 kLevelTower = 5;            // the tower: a sinking view down its shaft, the tree in the
                                                // encounter below, entered through the cave record
inline constexpr u8 kLevelSnow = 6;             // snow and penguins; the stage goes on in kLevelSnowPart2
inline constexpr u8 kLevelIceCave = 7;          // the crystal cave: ice rubble, as in kLevelSnow
inline constexpr u8 kLevelCastleGorilla = 8;    // the gorilla again, in the castle
inline constexpr u8 kLevelMinotaur = 9;         // the minotaur, the last opponent (a scripted fight)
inline constexpr u8 kLevelGorillaPart2 = 13;
inline constexpr u8 kLevelFinalRun = 14;        // leaving the view here is the ending, not a death
inline constexpr u8 kLevelSnowPart2 = 15;       // with wind and drifting snow

// Levels 8 and 9 are played in expert mode only: a beginner sees the CASTLE picture instead.
inline constexpr u8 kFirstExpertOnlyLevel = kLevelCastleGorilla;

// Levels 0..9 are the stages of the world map; from 10 on the level is a room or part reached
// from one of them, entered without the map and left without the exit sequence.
inline constexpr u8 kWorldMapLevels = 10;
constexpr bool on_world_map(unsigned level) { return level < kWorldMapLevels; }

}  // namespace pre2
