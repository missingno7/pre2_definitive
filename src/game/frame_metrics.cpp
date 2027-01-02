#include "game/frame_metrics.hpp"

#include "core/trap.hpp"
#include "game/player.hpp"
#include "game/sim.hpp"

namespace pre2 {

tables::FrameMetrics frame_metrics(const Sim& g, u16 frame) {
    if (frame < tables::kFrameMetrics.size()) return tables::kFrameMetrics[frame];
    if (frame == tables::kFrameCount) return {};
    if (frame == frame_number(kSlotFree)) return tables::kFreeSlotMetrics;
    if (frame == frame_number(kOpeningChargeWord)) {
        // Two bytes of the level's secret cell 51 and the height of its platform 2.
        const auto& level = g.st.level.block_template;
        const u16 hot = as_unsigned(level.platforms[2].y);
        return {level.cell_changes[51].saved_tile, level.cell_changes[51].timer_flags, lo8(hot), hi8(hot)};
    }
    unreachable_quirk("No size for this sprite frame");
}

}  // namespace pre2
