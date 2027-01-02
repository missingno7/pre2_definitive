// The game's reads into the original's neighbouring data (original_layout.hpp).
#include "game/original_layout.hpp"

#include "core/trap.hpp"
#include "game/player.hpp"
#include "game/player_internal.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/tables/camera.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

u16& null_record_x(Sim& g) { return g.st.session.null_record_x; }

// The step table's place in the original's data segment: VScrollDirtyStepPtr holds this offset
// plus the start index of the table it names. Only the pointer's own bytes, which a negative
// distance can read, depend on it.
constexpr u16 kVScrollStepTableOffset = 0x78C6;

// The unset player animation cursor reads this frame. Its height is the timer and flags of
// the level template's cell change 51.
constexpr u16 kNullAnimationFrame = frame_number(kNullRecordImageX);
constexpr unsigned kNullAnimationCell = 51;

// Reached in play:
//  - past the table, through the constant bytes after it: from the fine table into the coarse
//    one, from the coarse one into the jump arc table and the weapon records (camera.md 3.5,
//    unresolved.md R7, tables::kVScrollStepReadWindow). A down distance up to 143 px when the
//    player falls fast past row 11; an up distance without bound while the player is far above
//    the view. Further on the original reads game state: not modelled, it would need a move of a
//    long way in one step (an edit of the state).
//  - before the table: a negative distance (the band pulls the camera up while the player is
//    below the target row, e.g. -5; the level 8 boss fight in expert mode) wraps the 16-bit
//    offset. Counted back from the table: the two bytes of VScrollDirtyStepPtr itself
//    (little-endian, the low byte first), the zero word that ends the frame hot-spot table, then
//    that table's 460 (hot_x, hot_y) byte pairs from the last frame down (hot_y as the sprite
//    loader rewrote it).
u8 vertical_scroll_step_as_read(const Sim& g, u16 index) {
    if (index < tables::kVScrollStepReadWindow.size()) return tables::kVScrollStepReadWindow[index];
    const unsigned bytes_before = 0x10000u - index;   // 1 = the byte just before the table
    constexpr unsigned kPointerBytes = 2, kTerminatorBytes = 2;
    const unsigned hot_bytes = 2 * static_cast<unsigned>(tables::kFrameMetrics.size());
    if (bytes_before <= kPointerBytes) {
        const u16 pointer = static_cast<u16>(kVScrollStepTableOffset + g.st.session.vscroll_step_table.index);
        return bytes_before == 2 ? lo8(pointer) : hi8(pointer);
    }
    if (bytes_before <= kPointerBytes + kTerminatorBytes) return 0;
    if (bytes_before <= kPointerBytes + kTerminatorBytes + hot_bytes) {
        const unsigned offset = hot_bytes - (bytes_before - kPointerBytes - kTerminatorBytes);
        const tables::FrameMetrics& m = tables::kFrameMetrics[offset / 2];
        return (offset & 1) != 0 ? m.hot_y : m.hot_x;
    }
    unreachable_quirk("UpdateVerticalCamera: step index past the constant read window");
}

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

// Past the table the read lands in later data of the original. The heights are the odd bytes of a
// table at 0x7191 (stride 2); the level template, a copy of the level's state block, lies at 0x9203
// with its secret-cell records at offset B2Fh, five bytes each. The unset animation cursor's frame
// 0x1651 reads byte 2 (the timer and flags) of record 51. A ceiling push (CeilingTileHeadBump)
// can move the null record word by 16 px steps, and so the frame number the unset cursor reads:
// any frame whose height byte falls in those records is read there; others are not reachable.
u8 frame_height_as_read(const Sim& g, u16 frame) {
    const u16 index = frame_number(frame);
    if (index < tables::kFrameMetrics.size()) return tables::kFrameMetrics[index].height;
    constexpr int kCellChangeBytes = 5;
    constexpr int kTimerByte = 2;
    const int offset = kCellChangeBytes * static_cast<int>(kNullAnimationCell) + kTimerByte +
                       2 * (static_cast<int>(index) - kNullAnimationFrame);
    if (offset >= 0 && offset < kCellChangeBytes * static_cast<int>(assets::kCellChangeCount)) {
        const auto& c = g.st.level.block_template.cell_changes[offset / kCellChangeBytes];
        switch (offset % kCellChangeBytes) {
        case 0: return c.camouflage_tile;
        case 1: return c.saved_tile;
        case 2: return c.timer_flags;
        case 3: return lo8(c.cell);
        default: return hi8(c.cell);
        }
    }
    unreachable_quirk("FrameHeights read past the table outside the template cell-change records");
}

// The scripts start at 0x7B9F in the original's data; the unset cursor is 0 (the null record
// word) and the one after it 2. Read by the attack tail for the hammer.
u8 player_anim_cursor_low_byte(const Sim& g) {
    constexpr u16 kScriptsAddress = 0x7B9F;
    const tables::PlayerAnimRef cursor = g.st.slots.player.anim_cursor;
    if (cursor == tables::kNoPlayerAnim) return 0x00;
    if (cursor == kPlayerAnimPastNullRecord) return 0x02;
    return lo8(static_cast<u16>(kScriptsAddress + 2 * cursor.index));
}

}  // namespace pre2
