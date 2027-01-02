// The game's reads into the original's neighbouring data (original_layout.hpp).
#include "game/original_layout.hpp"

#include "core/trap.hpp"
#include "game/player.hpp"
#include "game/player_internal.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

// The unset player animation cursor reads this frame. Its height is the timer and flags of
// the level template's cell change 51.
constexpr u16 kNullAnimationFrame = frame_number(kOpeningChargeWord);
constexpr unsigned kNullAnimationCell = 51;

// The sprite pass culls the wrapped tree branches before reading their metrics. The other
// out-of-table frames read these values:
//   0x1651, the player with no animation (the unset cursor reads the null record word 0x5651; the
//     sprite pass and the hitbox check strip the flag bits): the level template's
//     cell_changes[51] bytes 1 and 2 (width, height) and platforms[2].y (hot x, hot y;
//     raw: LoadSpriteSheet's transform covers only the table frames). Reached on the first frame
//     of a life when the charge state is held at speed 0 (DEVIATIONS.md "Null animation walk").
//   0x1FFF (level 5: a hit while the target's second part is hidden flips the flash bit of its
//     free frame word 0xFFFF for one pass, UpdateLevel5Sequence; the hitbox check of a freed leaf
//     mirror reads the same index): width and height from the " EXPERT " text, hot x and hot y =
//     bytes 368h and 369h of the decoded font file, which is loaded there.
tables::FrameMetrics frame_metrics_as_read(const Sim& g, u16 index) {
    if (index < tables::kFrameMetrics.size()) return tables::kFrameMetrics[index];
    if (index == kNullAnimationFrame) {
        const auto& level = g.st.level.block_template;
        const auto& change = level.cell_changes[kNullAnimationCell];
        const u16 anchor = as_unsigned(level.platforms[2].y);
        return {change.saved_tile, change.timer_flags, lo8(anchor), hi8(anchor)};
    }
    if (index == frame_number(kSlotFree)) {
        const auto& raw = g.game_assets().font.raw;
        if (raw.size() <= tables::kFrameHotYAtIndex1FFFFontSheetOffset)
            unreachable_quirk("frame metrics: ALLFONTS.SQZ shorter than the frame-0x1FFF hot spot read");
        return {tables::kFrameWidthAtIndex1FFF, tables::kFrameHeightAtIndex1FFF,
                raw[tables::kFrameHotXAtIndex1FFFFontSheetOffset], raw[tables::kFrameHotYAtIndex1FFFFontSheetOffset]};
    }
    unreachable_quirk("frame number past the sprite tables");
}

}  // namespace pre2
