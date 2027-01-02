// The step of the vertical camera for distances outside of its tables (camera.md 3.5): what the
// original reads behind them while the hero is above the view, and before them while the camera band
// pulls the camera up past him. Needs no game files.
#include <cstdio>
#include <memory>

#include "game/level.hpp"
#include "game/sim.hpp"
#include "game/tables/camera.hpp"
#include "game/tables/sprites.hpp"

int main() {
    using namespace pre2;
    // Before the steps lie the hot spots of the last sprites, two zeros, and where the steps are (78C6h).
    for (unsigned n = 0; n < 236; ++n) {
        const auto& frame = tables::kFrameMetrics[tables::kFrameMetrics.size() - 118 + n / 2];
        if (tables::kVScrollSteps[n] != (n % 2 ? frame.hot_y : frame.hot_x)) return std::puts("The bytes before the steps are not the hot spots."), 1;
    }
    constexpr int kSteps = tables::kVScrollStepsBefore;
    if (tables::kVScrollSteps[kSteps - 4] || tables::kVScrollSteps[kSteps - 3] || tables::kVScrollSteps[kSteps - 2] != 0xC6 ||
        tables::kVScrollSteps[kSteps - 1] != 0x78) return std::puts("The four bytes before the steps are wrong."), 1;

    constexpr u16 kRow = 50;
    constexpr u8 kFine = 8;
    struct Case { int row_in_view, target, distance; u8 step; };
    constexpr Case cases[] = {
        {2, 8, 98, 14},      // a fine step
        {-1, 8, 140, 3},     // behind the fine steps lie the coarse ones
        {-3, 8, 170, 12},
        {-8, 8, 264, 0xBF},  // and behind them the arc of a jump
        {9, 3, -88, 0x1C},   // low in the view, pulled up by the band: a hot spot
    };
    for (const Case& c : cases) {
        auto state = std::make_unique<GameState>();
        auto output = std::make_unique<StepOutput>();
        const GameConfig config;
        const SimAssets assets;
        Sim sim{*state, assets, config, *output};
        reset_render_slots(*state);
        state->level.map_rows = 200;
        state->camera.camera_row = kRow;
        state->per_life.follow.fine_scroll = kFine;
        state->live.header.camera_band_top_row = kRow - 2;
        auto& hero = state->slots.player;
        hero.y = static_cast<i16>((kRow + c.target) * 16 + kFine - c.distance);
        hero.vel_y = c.target == 8 ? -16 : 16;
        update_camera_follow(sim);
        // The fine scroll is a byte. Below 0 it takes one row, however long the step is.
        int fine = static_cast<u8>(kFine - c.step), row = kRow;
        if (static_cast<i8>(fine) < 0) fine = static_cast<u8>(fine + 16), --row;
        if ((hero.y >> 4) - kRow != c.row_in_view || state->camera.camera_row != row || state->per_life.follow.fine_scroll != fine) {
            std::printf("Distance %d: the hero is in row %d of the view, the camera at %d + %d, expected %d + %d.\n", c.distance, (hero.y >> 4) - kRow,
                        state->camera.camera_row, state->per_life.follow.fine_scroll, row, fine);
            return 1;
        }
    }
}
