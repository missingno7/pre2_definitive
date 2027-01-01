// The wind script (recon c/render.c UpdateWindAndFlakes, its head; effects.md 5).
#include "game/wind.hpp"

#include "game/present_internal.hpp"
#include "game/random.hpp"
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

namespace {

constexpr u16 kFlakeFieldCells = 7000;      // 175 lines x 40 cells
constexpr u16 kFlakeOffsetMask = 0x1FFF;
constexpr u16 kFlakeFall = 79;              // 2 * 40 - 1

}  // namespace

// Original: UpdateWindAndFlakes, after the wind's step (step_wind, wind.cpp). The snow while there
// is wind: the wind is the number of flakes.
void update_snow(Sim& g) {
    GameState& s = g.st;
    const unsigned flakes = s.per_life.world.snow_wind;
    if (flakes == 0) return;
    // The wind scripts limit the wind to FFh; more than 256 flakes would walk past FlakeTable into
    // the flies. (c/render.c clamps it to 256 in the widescreen simulation; the scripts never
    // reach it, so the trap stands in both.) The snow field stays the original 320 x 176
    // screen-space field; a wider view tiles it (render/faithful.cpp draw_dots).
    if (flakes > kFlakeCount) unreachable_quirk("UpdateWindAndFlakes: SnowWind past FlakeTable");

    // Each flake falls; the first half (rounded up) are large.
    for (unsigned i = 0; i < flakes; ++i) {
        u16& flake = s.life.flake_table[i];
        flake = static_cast<u16>(flake + kFlakeFall);
        // The pixel phase: bit 7 of the flake word's low byte, and bit 0 as the high bit.
        const unsigned phase = ((flake >> 7) & 1) | ((flake & 1) << 1);
        // The flake moves with the camera: one cell per camera column.
        u16 cell_offset = static_cast<u16>((flake - s.camera.camera_col) & kFlakeOffsetMask);
        if (cell_offset >= kFlakeFieldCells) {
            cell_offset = static_cast<u16>(cell_offset - kFlakeFieldCells);
            flake = cell_offset;   // quirk: the wrapped, camera-relative value is stored back
        }
        present_detail::record_snow_flake(s.present.frame, cell_offset, phase, flakes - i > flakes / 2);
    }
    // One random flake gets a new random place.
    const u8 renewed = next_wind_random(g);
    const u8 high = next_wind_random(g);
    const u8 low = next_wind_random(g);
    s.life.flake_table[renewed] = static_cast<u16>(high << 8 | low);
}

}  // namespace pre2
