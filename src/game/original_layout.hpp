// Where the game depends on the original program's memory layout.
//
// A few of the original's reads go past the end of a table (or before its start), through a
// pointer it never set, or take a value that is really an address. They read whatever the
// original's data segment holds at that place: the next table, the level data, live state. The
// game can reach some of them in play, and what they read changes what happens, so they are part
// of the game. Each one is a function here. Each function is bounded: it models the bytes play
// can reach, says what the original keeps there, when play gets there and why the value is what
// it is; anything further traps (core/trap.hpp), because there the original reads state this
// program does not lay out. Nothing else in the game reads past a table or knows an address of
// the original. The constant bytes these reads can reach are named tables with their provenance,
// generated from the reconstruction (game/tables/*.hpp, docs/TABLE_MAP.md).
//
// The same kind of dependency outside the game's routines, for the complete list:
//  - tables that carry the bytes read past their end as extra entries: kBonusItemClass entry 70h
//    (the low byte of StompPopupFrames, tables/items.hpp), the player state handler 8 ('LE' of a
//    text, run as a bare return: the glider's hurt state, tables/player.hpp), the projectile kinds
//    2 and 3 (data words 0x0022, 0x003A; no shipped weapon: traps), kVScrollStepReadWindow
//    (tables/camera.hpp);
//  - the stray tile graphic: a TileIndexTable word 0xFFFF reads 128 bytes of sprite frame 19Fh
//    (game/level_load.cpp stray_tile_graphic, tables/level.hpp kStrayTileGraphic*);
//  - the level segment past the map: map reads below MapRows read the backdrop's planar bytes
//    (game/level_load.cpp fill_level_segment, overlay_backdrop; DEVIATIONS.md "Cells above the
//    map" for the rows above it);
//  - the cells a rising trap block vacates: the scene heap's residue as tables
//    (tables/level.hpp, decision D1);
//  - the digit '1' glyph's two bytes overwritten with the font's load segment
//    (runtime/screens_credits.cpp);
//  - the map screens' font reads past the 10528-byte font (read 0) and their display ring
//    (runtime/screens_map.cpp);
//  - the sprite blitter's unchecked source arithmetic reading past a frame into its neighbours
//    (render/assets.hpp SpriteSource);
//  - the sound driver's reads past its tables and buffers (audio/core/quirks.hpp,
//    audio/core/data_segment.hpp) and the tail bytes of its stale buffers (audio/engine.cpp).
// What the original reads where this program has no memory image (the null animation walk past
// its first step, a level-start fill through a stale segment register) is in DEVIATIONS.md.
#pragma once

#include "core/int.hpp"

namespace pre2 {

struct Sim;
struct ProjectileSlot;

// ---- the word at the start of the data segment ---------------------------------------------------
//
// The original's data segment starts with the last two words of its code segment: 0x5651, 0x5756.
// Two of its pointers are 0 until set, and they address those words: the player's animation
// cursor before the first script of a life (STATE_MAP.md open question 1), and the ceiling push
// record (CeilingPushPtr), which is never set. An unset animation cursor reads 0x5651 as its frame
// word (non-negative: not a jump); the ceiling push (CeilingPushPtr) reads 0x5651 as its X and
// 0x5756 as its Y and can move the X by 16 px (physics-and-collision.md 9). The X is session state
// (SessionState::null_record_x), never reset; nothing writes the Y.
inline constexpr u16 kNullRecordImageX = 0x5651;
inline constexpr u16 kNullRecordY = 0x5756;
u16& null_record_x(Sim& g);

// ---- the vertical scroll step past its table -----------------------------------------------------
//
// UpdateVerticalCamera indexes the step table with the 16-bit pixel distance and no bound:
// `index` is the start of the table in use (VScrollStepRef: 0 fine, 132 coarse) plus the
// distance, both counted from the fine table's first byte. Within the 594 constant bytes from
// there it reads tables::kVScrollStepReadWindow; a negative distance wraps to the bytes before
// the table.
u8 vertical_scroll_step_as_read(const Sim& g, u16 index);

// ---- sprite frames past the frame tables ---------------------------------------------------------
//
// A frame's size and hot spot (FrameWidths, FrameHeights, FrameHotX, FrameHotY) by its index
// (the frame word without the mirror and flash bits; the sprite pass keeps the drawn bit, the
// hitbox check does not). Past the 460 frames of the tables the original reads the data that
// follows them; the frame numbers play can produce there are modelled. `size_known` false: only
// the hot X is known (the frame stands where the sprite pass culls it before it needs the rest).
struct FrameMetricsAsRead {
    u8 width = 0;
    u8 height = 0;
    u8 hot_x = 0;
    u8 hot_y = 0;
    bool size_known = true;
};
FrameMetricsAsRead frame_metrics_as_read(const Sim& g, u16 index);

// The height of a body frame as UpdatePlayerCollision reads it (FrameHeights[frame number]): the
// table, or past it the bytes of the level template's secret-cell records it reaches.
u8 frame_height_as_read(const Sim& g, u16 frame);

// ---- values that are addresses -------------------------------------------------------------------

// The low byte of the player's animation cursor as the original held it: a data address.
u8 player_anim_cursor_low_byte(const Sim& g);

// The attack's release frame while falling: the Y offset the original reads for the hidden player
// sprite, from a word it never meant to read (STATE_MAP.md open question 2).
i16 attack_tail_y_offset(const Sim& g, u8 weapon, bool throw_failed);

// The throw: the Y offset of the hidden player sprite, the word at the new projectile's record
// plus its whole-pixel Y speed plus 6 (STATE_MAP.md open question 2).
i16 throw_tail_y_offset(const ProjectileSlot& projectile, i16 rise_px);

// ---- tile properties before the table ------------------------------------------------------------

// TileFlagsTable[id] for an id that counts down in 16 bits (the bridge's walk back to the first
// tile of its run): below tile 0 it reads the end of the table before it.
u8 tile_flags_wide(const Sim& g, u16 id);

}  // namespace pre2
