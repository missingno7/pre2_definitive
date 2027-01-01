// The sixteen levels (level-progression.md 3). A level is its id 0..15, loaded from LEVEL1..9 and
// LEVELA..LEVELG; the player sees levels 0..9 as the stages 1..10 of the world map, and reaches
// the others from them: three bonus rooms (10..12), the second parts of two stages (13 and 15)
// and the final run (14). The ids the game's rules single out are named here by what is there.
#pragma once

#include "core/int.hpp"
#include "game/tables/level.hpp"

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

// Only these levels have a 20-column world backing.
constexpr int backing_end_column(unsigned level) {
    return level == kLevelMinotaur || level == kLevelFinalRun ? 20 : 256;
}

// Levels 8 and 9 are played in expert mode only: a beginner sees the CASTLE picture instead.
inline constexpr u8 kFirstExpertOnlyLevel = kLevelCastleGorilla;

// Levels 0..9 are the stages of the world map; from 10 on the level is a room or part reached
// from one of them, entered without the map and left without the exit sequence.
inline constexpr u8 kWorldMapLevels = 10;
constexpr bool on_world_map(unsigned level) { return level < kWorldMapLevels; }

// ---- stages in two parts, bonus rooms, the percent totals (level-progression.md 3) -----------

// tables::kWarpLevelTable's entry of a stage that has neither a bonus room nor a second part.
inline constexpr u8 kNoWarpEntry = 0xFF;

// Stages 1, 2, 3, 6 and 9 have an entry (a second part or a bonus room; stage 6's 0 only marks
// it as two-part). `level` is on the world map.
constexpr bool has_warp_entry(unsigned level) { return tables::kWarpLevelTable[level] != kNoWarpEntry; }

// Where a warp from the stage `level` (on the world map) leads: its bonus room (10..12, 14),
// or the table's entry when it has none (no warp exists there).
constexpr u8 warp_destination(unsigned level) { return tables::kWarpLevelTable[level]; }

// The stage a warp from level `level` (10..15) returns to. quirk (unresolved.md R11): the original
// finds it with an unbounded equality scan of WarpLevelTable and takes the scan distance
// (tables::kWarpReverseScan); from levels 13 and 15, which have no warp, the scan ends outside
// the table, past the world map.
constexpr u8 warp_return_level(unsigned level) { return tables::kWarpReverseScan[level - kWorldMapLevels]; }

// The level number the open exit leaves in CurrentLevel. The first part of a two-part stage
// leaves through the number below its second part (the level then advances by one, without the
// exit sequence, into the second part); the second part leaves through the first part's number,
// whose tally and world map follow. Every other level keeps its number.
constexpr u8 level_after_exit(u8 level) {
    if (level == kLevelGorilla) return kLevelGorillaPart2 - 1;
    if (level == kLevelGorillaPart2) return kLevelGorilla;
    if (level == kLevelSnow) return kLevelSnowPart2 - 1;
    if (level == kLevelSnowPart2) return kLevelSnow;
    return level;
}

// LoadLevel's percent totals (items-and-scoring.md 7). A level above 10 (the bonus rooms 11 and
// 12, the second parts 13 and 15, the final run 14) keeps half the item and secret totals of the
// level before it, and the counts collected there; every other level starts from 0. quirk: bonus
// room 10 is not above 10, so it starts from 0 although stage 3, which leads there, doubled its
// totals: back on stage 3 the percent covers the room alone.
constexpr bool keeps_half_of_previous_totals(unsigned level) { return level > kWorldMapLevels; }

// A stage with a second part or a bonus room counts its totals twice, so that what the next level
// halves is the stage's own share.
constexpr bool doubles_percent_totals(unsigned level) { return on_world_map(level) && has_warp_entry(level); }

}  // namespace pre2
