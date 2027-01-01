// The wind (effects.md 5): a level's wind script raises and limits WorldLife::snow_wind, which
// pushes the hero left (ApplyWindDrift), quickens the animated tiles and is the number of snow
// flakes drawn (update_snow). Only the snow level's second part has a script that
// blows; every other level's is empty.
#pragma once

#include "core/int.hpp"
#include "game/tables/refs.hpp"

namespace pre2 {

struct Sim;

// One entry of a wind script, as the scripts' word heap (tables::kWindScripts) holds it: from
// its start frame on, every wind step adds `step` to the wind; the wind is kept within 0..limit
// (signed) while the entry runs; the script moves to the next entry once that one's start frame
// has passed. A script ends with a start-frame word of kWindScriptEnd.
struct WindEntry {
    u16 start_frame;
    u16 step;              // added to the 16-bit wind (it wraps)
    i16 limit;
    u16 next_start_frame;  // the next entry's start frame (kWindScriptEnd after the last: it never passes)
};
inline constexpr u16 kWindScriptEnd = 0xFFFF;
inline constexpr u16 kWindEntryWords = 3;

// Whether the script has run out at `at` (no entry there).
bool wind_script_ended(tables::WindScriptRef at);
// The entry at `at` (not at the script's end).
WindEntry wind_entry(tables::WindScriptRef at);

// The wind's step, once per frame before the snow is drawn: the wind clock counts the frame, and
// every 4th sprite pass the running entry adds its step, the script moves on when the next entry
// is due, and the wind is limited. Original: the head of UpdateWindAndFlakes.
void step_wind(Sim& g);

// The snow the wind blows: as many flakes as the wind's strength move and are drawn, and one is
// put in a new random place. Called right after step_wind. Original: UpdateWindAndFlakes
// after its wind step.
void update_snow(Sim& g);

}  // namespace pre2
