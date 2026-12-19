// The wind script (recon c/render.c UpdateWindAndFlakes, its head; effects.md 5).
#include "game/wind.hpp"

#include "game/sim.hpp"
#include "game/tables/level.hpp"

namespace pre2 {

bool wind_script_ended(tables::WindScriptRef at) { return tables::kWindScripts[at.index] == kWindScriptEnd; }

WindEntry wind_entry(tables::WindScriptRef at) {
    const auto& words = tables::kWindScripts;
    const std::size_t i = at.index;
    return WindEntry{words[i], words[i + 1], static_cast<i16>(words[i + 2]), words[i + kWindEntryWords]};
}

void step_wind(Sim& g) {
    GameState& s = g.st;
    WindLife& wind = s.life.wind;
    wind.frames = static_cast<u16>(wind.frames + 1);
    if ((s.per_life.clock.sprite_pass_counter & 3) != 0) return;
    if (wind_script_ended(wind.entry)) return;
    const u16 frame = wind.frames;
    const WindEntry entry = wind_entry(wind.entry);
    u16& strength = s.per_life.world.snow_wind;
    if (entry.start_frame < frame) {
        strength = static_cast<u16>(strength + entry.step);
        if (entry.next_start_frame < frame) wind.entry.index = static_cast<u16>(wind.entry.index + kWindEntryWords);
    }
    // The limit is the entry's that was running when the step began.
    i16 limited = static_cast<i16>(strength);
    if (limited < 0) limited = 0;
    if (entry.limit < limited) limited = entry.limit;
    strength = static_cast<u16>(limited);
}

}  // namespace pre2
