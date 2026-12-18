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

// The level 5 tree's pose row FFh: frame word 0x2D2D with the drawn bit cleared.
constexpr u16 kFramePoseRowFF = 0x0D2D;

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
        const u16 pointer = static_cast<u16>(kVScrollStepTableOffset + g.st.session.vscroll_dirty_step_ptr.index);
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

// The four frame numbers past the tables that play produces, and what the original reads for
// them:
//   0x1651, the player with no animation (the unset cursor reads the null record word 0x5651; the
//     sprite pass and the hitbox check strip the flag bits): the level template's
//     cell_changes[51] bytes 1 and 2 (width, height) and terrain_entities[2].y (hot x, hot y;
//     raw: LoadSpriteSheet's transform covers only the table frames). Reached on the first frame
//     of a life when the charge state is held at speed 0 (DEVIATIONS.md "Null animation walk").
//   0x0D2D, the level 5 tree's pose row FFh (frame word 0x2D2D, bosses.md 3.3, its drawn bit
//     cleared by the pass): hot x = the high byte of live effect_sources[14].frame. Its width and
//     height lie inside the spawner list; the pose row places the slot at X 0x2D2D or 0x452D,
//     always culled, so a draw that would need them traps instead of guessing.
//   0x1938, the tree's pose row FEh (frame word 0x3938 at X 0x3534): hot x is a constant of
//     BossJointTable; culled in X like 0x0D2D.
//   0x1FFF (level 5: a hit while the target's second part is hidden flips the flash bit of its
//     free frame word 0xFFFF for one pass, UpdateLevel5Sequence; the hitbox check of a freed leaf
//     mirror reads the same index): width and height from the " EXPERT " text, hot x and hot y =
//     bytes 368h and 369h of the decoded font file, which is loaded there.
FrameMetricsAsRead frame_metrics_as_read(const Sim& g, u16 index) {
    const GameState& s = g.st;
    FrameMetricsAsRead m;
    if (index < tables::kFrameMetrics.size()) {
        const tables::FrameMetrics& t = tables::kFrameMetrics[index];
        m.width = t.width;
        m.height = t.height;
        m.hot_x = t.hot_x;
        m.hot_y = t.hot_y;
        return m;
    }
    if (index == frame_number(kNullRecordImageX)) {
        const assets::LevelBlock& tpl = s.level.block_template;
        m.width = tpl.cell_changes[51].saved_tile;
        m.height = tpl.cell_changes[51].timer_flags;
        m.hot_x = lo8(as_unsigned(tpl.terrain_entities[2].y));
        m.hot_y = hi8(as_unsigned(tpl.terrain_entities[2].y));
        return m;
    }
    if (index == kFramePoseRowFF) {
        m.hot_x = hi8(s.live.effect_sources[14].frame);
        m.size_known = false;
        return m;
    }
    if (index == tables::kFramePoseRowFESlot107) {
        m.hot_x = tables::kFrameHotXAtIndex1938;
        m.size_known = false;
        return m;
    }
    if (index == frame_number(kSlotFree)) {
        const auto& raw = g.game_assets().font.raw;
        if (raw.size() <= tables::kFrameHotYAtIndex1FFFFontSheetOffset)
            unreachable_quirk("frame metrics: ALLFONTS.SQZ shorter than the frame-0x1FFF hot spot read");
        m.width = tables::kFrameWidthAtIndex1FFF;
        m.height = tables::kFrameHeightAtIndex1FFF;
        m.hot_x = raw[tables::kFrameHotXAtIndex1FFFFontSheetOffset];
        m.hot_y = raw[tables::kFrameHotYAtIndex1FFFFontSheetOffset];
        return m;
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
    constexpr u32 kFrameHeightsAddress = 0x7191;
    constexpr u32 kTemplateAddress = 0x9203;
    constexpr u32 kCellChangesInBlock = 0x8C8D - 0x815E;   // offset of the records in a level block
    constexpr u32 kTemplateCellChanges = kTemplateAddress + kCellChangesInBlock;
    constexpr u32 kCellChangeBytes = 5;
    const u32 address = kFrameHeightsAddress + 2u * index;
    if (address >= kTemplateCellChanges && address < kTemplateCellChanges + kCellChangeBytes * assets::kCellChangeCount) {
        const u32 offset = address - kTemplateCellChanges;
        const assets::CellChange& c = g.st.level.block_template.cell_changes[offset / kCellChangeBytes];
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
    const tables::PlayerAnimRef cursor = g.st.slots.player.anim_ptr;
    if (cursor == tables::kNoPlayerAnim) return 0x00;
    if (cursor == kPlayerAnimPastNullRecord) return 0x02;
    return lo8(static_cast<u16>(kScriptsAddress + 2 * cursor.index));
}

// The original reads the word in the player record (a melee weapon) or in dust record 0 (a
// throwing weapon whose throw found no free slot), at an offset set by the weapon number. Each
// combination reads these bytes (low, high):
//   the club, player: its X speed;
//   the hammer, player: the animation key and the animation cursor's low byte;
//   the axe, dust record 0: a byte never written (0) and its blink countdown;
//   the double axe, dust record 0 (into record 1): record 1's Y high byte and frame low byte.
// The other combinations would need a throwing weapon that throws from the player record or a
// melee weapon that throws: none of the four does.
i16 attack_tail_y_offset(const Sim& g, u8 weapon, bool throw_failed) {
    const RenderSlots& sl = g.st.slots;
    u16 word = 0;
    if (!throw_failed && weapon == kWeaponClub) word = as_unsigned(sl.player.vel_x);
    else if (!throw_failed && weapon == kWeaponHammer) word = make16(sl.player.current_anim_id, player_anim_cursor_low_byte(g));
    else if (throw_failed && weapon == kWeaponAxe) word = make16(0, sl.trail[0].blink);
    else if (throw_failed && weapon == kWeaponDoubleAxe) word = make16(hi8(as_unsigned(sl.trail[1].y)), lo8(sl.trail[1].frame));
    else unreachable_quirk("attack tail: weapon / record combination without a throw flag match");
    return static_cast<i16>(word);
}

// For the two shipped launch speeds (-4, -2 px) the word is the projectile's Y or its frame word.
i16 throw_tail_y_offset(const ProjectileSlot& projectile, i16 rise_px) {
    u16 word = 0;
    if (rise_px == -4) word = as_unsigned(projectile.y);
    else if (rise_px == -2) word = projectile.frame;
    else unreachable_quirk("projectile launch VelY other than -40h / -20h");
    return static_cast<i16>(word);
}

// The bridge's ids count down from a dipped tile to the first id of its run; a run that starts at
// tile 0 goes on to 0xFFFF, 0xFFFE, ..., which read the end of GroundTypeTable, the table before
// TileFlagsTable in the level's state block.
u8 tile_flags_wide(const Sim& g, u16 id) {
    if (id < 0x100) return g.st.level.tables.tile_flags_table[id];
    if (id >= 0xFF00) return g.st.level.tables.ground_type_table[id & 0xFF];
    unreachable_quirk("TileFlagsTable read far outside the table");
}

}  // namespace pre2
