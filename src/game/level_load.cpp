// Level load: LoadLevel and the level-load routines of c/render.c (LoadLevelTileSet,
// ClassifyTileCache, BuildAnimatedTileTables, ScrollEffectSources, RebaseEntitySpriteRefs,
// ApplySecretTilePatches, BuildDecorList, SavePristineTriggerRows).
// level-format.md 4..7, proximity-trap-residue.md 2 and 7.4, passwords.md.
#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

#include "assets/level.hpp"
#include "assets/sprites.hpp"
#include "core/trap.hpp"
#include "game/effects.hpp"
#include "game/level.hpp"
#include "game/level_internal.hpp"
#include "game/sim.hpp"
#include "game/tables/level.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {
namespace {

using assets::Tile16;

// Planar graphics: a byte holds one bit-plane of eight pixels, the leftmost in bit 7. A planar
// picture is four planes of 8000 bytes, 40 bytes a row.
constexpr u8 pixel_bit(unsigned b) { return static_cast<u8>(0x80u >> b); }
constexpr std::size_t kPlaneBytes = 8000;
constexpr std::size_t kRowBytes = 40;

// ---- the stray cache graphic of TileIndexTable words 0xFFFF (proximity-trap-residue.md 7.4) ------

// Byte offset of the stray graphic in the expanded sprite sheet, recomputed from the frame table:
// frames in table order, each a mask block and four plane blocks of (width / 8) * height bytes.
constexpr u32 stray_graphic_sheet_offset() {
    u32 off = 0;
    for (u16 f = 0; f < tables::kStrayTileGraphicFrame; ++f) {
        const tables::FrameMetrics& m = tables::kFrameMetrics[f];
        off += 5u * ((m.width + 7u) / 8u) * m.height;
    }
    const tables::FrameMetrics& m = tables::kFrameMetrics[tables::kStrayTileGraphicFrame];
    return off + tables::kStrayTileGraphicBlock * ((m.width + 7u) / 8u) * m.height + tables::kStrayTileGraphicBlockByte;
}
static_assert(stray_graphic_sheet_offset() == tables::kStrayTileGraphicSheetOffset);
static_assert(tables::kStrayTileGraphicBlock == 2);   // block 2 = plane 1 (block 0 is the mask)

constexpr u32 stray_block_bytes() {
    const tables::FrameMetrics& m = tables::kFrameMetrics[tables::kStrayTileGraphicFrame];
    return ((m.width + 7u) / 8u) * m.height;
}
static_assert(tables::kStrayTileGraphicBlockByte + tables::kStrayTileGraphicSize <= stray_block_bytes());

// UploadSpriteTiles with a TileIndexTable word 0xFFFF reads the tile graphic from a sheet offset
// that wraps into frame 19Fh: 128 bytes from byte 43 of that frame's plane-1 block, taken as a
// tile graphic (bytes 32p..32p+31 = plane p, two bytes per row, bit 7 leftmost).
Tile16 stray_tile_graphic(const assets::SpriteSheet& sheet) {
    const u16 frame = tables::kStrayTileGraphicFrame;
    if (sheet.size() <= frame) unreachable_quirk("stray tile graphic: sprite sheet without frame 19Fh");
    const assets::SpriteFrame& fr = sheet[frame];
    const tables::FrameMetrics& m = tables::kFrameMetrics[frame];
    if (fr.width != m.width || fr.height != m.height) {
        unreachable_quirk("stray tile graphic: sprite sheet frame 19Fh differs from kFrameMetrics");
    }
    const unsigned row_bytes = fr.row_bytes();
    // Byte q of the frame's plane-1 block: colour bit 1 of eight pixels.
    auto plane1_byte = [&](unsigned q) {
        const unsigned row = q / row_bytes;
        const unsigned col = (q % row_bytes) * 8;
        u8 v = 0;
        for (unsigned b = 0; b < 8; ++b) {
            const unsigned x = col + b;
            if (x < fr.width && (fr.at(static_cast<int>(x), static_cast<int>(row)) & 0x02) != 0) v |= pixel_bit(b);
        }
        return v;
    };
    Tile16 t;
    for (unsigned i = 0; i < tables::kStrayTileGraphicSize; ++i) {
        const u8 byte = plane1_byte(tables::kStrayTileGraphicBlockByte + i);
        const unsigned plane = i / 32;
        const unsigned row = (i % 32) / 2;
        const unsigned half = i % 2;
        for (unsigned b = 0; b < 8; ++b) {
            if ((byte & pixel_bit(b)) != 0) t.pixels[row * 16 + half * 8 + b] |= static_cast<u8>(1u << plane);
        }
    }
    return t;
}

// ---- the map's memory (the original's level segment) --------------------------------------------

// The planar byte of colour bit `plane` of pixels 8 * half .. 8 * half + 7 of a tile row.
u8 tile_plane_byte(const Tile16& t, unsigned plane, unsigned row, unsigned half) {
    u8 v = 0;
    for (unsigned b = 0; b < 8; ++b) {
        if (((t.pixels[row * 16 + half * 8 + b] >> plane) & 1) != 0) v |= pixel_bit(b);
    }
    return v;
}

}  // namespace

// The 64K of the map's memory (the original's level segment) as LoadLevel leaves it. The original
// stashes it in video memory while UNION.SQZ is decoded over it and copies it back so that every
// byte gets back its value:
// the decoded level file (level-format.md 7 step 6): the map (MapRows x 256), TileIndexTable (256
// little-endian words), the file graphics (128 planar bytes each: plane 0..3, 16 rows x 2 bytes)
// and the level's state block. The backdrop load then overwrites it from row MapRows on
// (overlay_backdrop): unguarded map reads past MapRows read backdrop bytes (STATE_MAP open
// question 3). In every shipped level the backdrop's 32000 bytes cover TileIndexTable and the
// file graphics (level 7 comes closest: its graphics end 256 bytes before the backdrop does), so
// only the state block's tail outlasts it (level 7: its last 4773 bytes); a level with more
// graphics would leave the planar bytes of its last ones readable, and they are written.
// Past the end of the decoded file the segment holds what the decoder's work area and earlier
// loads left there (for the LZSS files the compressed file from offset 11h, one paragraph after
// the allocation; before and beyond it, memory of earlier screens): not part of the decoded
// assets. Value 0 here. The player dies below row MapRows + 1, but everything that goes above the
// map's top (loose pieces, creatures, thrown weapons, the player) asks for a cell of row -1 and
// below, and the 16-bit offset wraps to the segment end: the original reads these leftovers, here
// the sky is empty (docs/DEVIATIONS.md, "Cells above the map").
void fill_map_memory(LevelState& level, const assets::LevelFile& file) {
    std::array<u8, kMapBytes>& seg = level.map;
    seg.fill(0);
    std::size_t pos = 0;
    auto put = [&](unsigned byte) {
        if (pos < seg.size()) seg[pos] = static_cast<u8>(byte);
        ++pos;
    };
    for (u8 v : file.map) put(v);
    for (u16 w : file.tile_index) {
        put(lo8(w));
        put(hi8(w));
    }
    for (const Tile16& t : file.graphics) {
        for (unsigned plane = 0; plane < 4; ++plane) {
            for (unsigned row = 0; row < 16; ++row) {
                for (unsigned half = 0; half < 2; ++half) put(tile_plane_byte(t, plane, row, half));
            }
        }
    }
    for (u8 v : file.state) put(v);
}

namespace {

// LoadLevel, after the copy-back: LoadSqzFile(BACKn) decodes the backdrop right after the map
// (render.c LoadLevel, NextFreeSegment): its 32000 planar bytes (plane 0..3, 8000 each, 40-byte
// rows) overwrite the segment from offset MapRows * 256. Not modelled: one word 40 rows past
// MapRows that LoadLevel then overwrites with a word of video memory, beyond any view or map read.
void overlay_backdrop(Sim& g, const assets::IndexedImage& back) {
    decode_picture_into_map_memory(g, back, std::size_t{g.st.level.map_rows} << 8);
}

// ---- tile cache classification -------------------------------------------------------------------

// The graphic UploadSpriteTiles / LoadLevelTileSet put into the cache slot of tile id `t`: a tile
// word below 100h is a graphic of the level file, a larger one a graphic of UNION.SQZ.
const Tile16& cache_graphic(const Sim& g, const assets::LevelFile& file, const Tile16& stray, unsigned t) {
    const u16 w = file.tile_index[t];
    if (w < 0x100) {
        if (w >= file.graphics.size()) unreachable_quirk("LoadLevelTileSet: tile word past the file graphics");
        return file.graphics[w];
    }
    if (w == assets::kUnusedTileIndex) return stray;   // quirk: proximity-trap-residue.md 7.4
    const std::vector<Tile16>& shared = g.game_assets().shared_tiles.tiles;
    if (static_cast<std::size_t>(w - 0x100) >= shared.size()) {
        unreachable_quirk("UploadSpriteTiles: tile word past UNION.SQZ (cache graphic from unmodelled memory)");
    }
    return shared[w - 0x100];
}

// ClassifyTileCache: per tile id in order, by its colour-0 (transparent) pixels: none = class 0
// (opaque), all = class 1 (empty), some = the next masked class from 2 on (the count is a byte
// and wraps). Classes 1 and masked set GridDirtyFlag (never cleared here).
void classify_tile_cache(Sim& g, const assets::LevelFile& file) {
    const Tile16 stray = stray_tile_graphic(g.game_assets().sprites);
    u8 masked_class = 1;
    for (unsigned t = 0; t < assets::kTileIdCount; ++t) {
        const Tile16& gfx = cache_graphic(g, file, stray, t);
        const auto transparent = std::count(gfx.pixels.begin(), gfx.pixels.end(), u8{0});
        if (transparent == 0) {
            g.st.level.tile_class_table[t] = 0;
        } else if (transparent == static_cast<std::ptrdiff_t>(gfx.pixels.size())) {
            g.st.level.tile_class_table[t] = 1;
            g.st.present.overlay_tiles_in_view = 1;
        } else {
            ++masked_class;
            g.st.level.tile_class_table[t] = masked_class;
            g.st.present.overlay_tiles_in_view = 1;
        }
    }
    g.st.present.prev_camera_col = kRedrawRequestAtLoad;   // the next frame redraws everything
}

// BuildAnimatedTileTables: every tile is its own frame in the three phase tables, except an
// animated triple: a tile t with TileFlagsTable bit 80h and the two after it cycle t -> t+1 -> t+2
// (phase p shows t + (i + p) mod 3 for tile t + i). AnimVisibleFlag = 1 when any triple exists.
void build_animated_tile_tables(Sim& g) {
    LevelState& lv = g.st.level;
    bool any_animated = false;
    for (unsigned t = 0; t < assets::kTileIdCount; ++t) {
        if ((lv.tables.tile_flags_table[t] & 0x80) == 0) {
            for (auto& phase : lv.anim_phase_tables) phase[t] = static_cast<u8>(t);
            lv.anim_tile_flags[t] = 0;
            continue;
        }
        // quirk: a triple starting at FEh or FFh writes past the 256-byte tables (into the
        // next phase table, AnimTileFlags and IrisPointX); no shipped level has one.
        if (t > 0xFD) unreachable_quirk("BuildAnimatedTileTables: animated triple past tile FDh");
        any_animated = true;
        for (unsigned p = 0; p < 3; ++p) {
            for (unsigned i = 0; i < 3; ++i) lv.anim_phase_tables[p][t + i] = static_cast<u8>(t + (i + p) % 3);
        }
        for (unsigned i = 0; i < 3; ++i) lv.anim_tile_flags[t + i] = 1;
        t += 2;
    }
    g.st.present.animated_tiles_in_view = any_animated ? 1 : 0;
}

// ---- level fix-ups ---------------------------------------------------------------------------------

// The level's sprites come in two banks, numbered by the level file from SpriteBankA and
// SpriteBankB; the game draws them from frame 35h and 138h.
inline constexpr u16 kBankAFirstFrame = 0x35;
inline constexpr u16 kBankBFirstFrame = 0x138;

// Original: ScrollEffectSources. Every placed pickup and platform frame moves from bank A's file numbering
// to frame 35h (the plain difference: frames of bank B move by the same amount; RebaseEntity-
// SpriteRefs resets SpriteBankA afterwards).
void rebase_pickup_and_platform_frames(Sim& g) {
    const u16 bank_a = g.st.live.sprite_banks.sprite_bank_a;
    for (assets::Pickup& pickup : g.st.live.pickups) {
        if (!pickup.is_unused()) pickup.frame = pickup.frame - bank_a + kBankAFirstFrame;
    }
    for (assets::Platform& platform : g.st.live.platforms) {
        if (!platform.is_free()) platform.sprite = platform.sprite - bank_a + kBankAFirstFrame;
    }
}

// RebaseEntitySpriteRefs: unless SpriteBankA is kNoSpriteBank, each spawner's sprite moves into the bank
// it belongs to (unsigned compares: B first, then A; a sprite below A stays); then the banks
// read 35h and 138h. The original walks the arena while the stride byte is <= 32h; the parsed
// list ends at the first stride >= 32h (FFh in every shipped file).
void rebase_spawner_sprite_refs(Sim& g) {
    assets::LevelBlock& live = g.st.live;
    const u16 bank_a = live.sprite_banks.sprite_bank_a;
    const u16 bank_b = live.sprite_banks.sprite_bank_b;
    if (bank_a != assets::kNoSpriteBank) {
        for (u16 i = 0; i < live.spawners.count; ++i) {
            assets::Spawner& spawner = live.spawners.records[i];
            const u16 sprite = spawner.sprite;
            if (spawner.is_retired()) continue;
            if (sprite >= bank_b) spawner.sprite = sprite - bank_b + kBankBFirstFrame;
            else if (sprite >= bank_a) spawner.sprite = sprite - bank_a + kBankAFirstFrame;
        }
    }
    live.sprite_banks.sprite_bank_a = kBankAFirstFrame;
    live.sprite_banks.sprite_bank_b = kBankBFirstFrame;
}

// ApplySecretTilePatches: each secret cell shows its camouflage tile; the map's tile is kept in
// the record for the reveal. SecretCellTotal counts them.
void apply_secret_tile_patches(Sim& g) {
    u16 placed = 0;
    for (assets::CellChange& secret : g.st.live.cell_changes) {
        const u16 cell = secret.cell;
        if (secret.is_consumed()) continue;
        ++placed;
        secret.saved_tile = g.st.level.map[cell];
        g.st.level.map[cell] = secret.camouflage_tile;
    }
    g.st.level.secret_cell_total += placed;
}

// BuildDecorList: the level-code display. Placed digit sprites (frame & 0x1FFF in 11Bh..12Ah, the
// sixteen hex digits) in order of X (unsigned; equal X keep their table order) show, four at a
// time, the level's code (ComputePasswordCode of CurrentLevel, + 0Ah in expert mode), top digit
// first. Nothing when their count is 0 or not a multiple of four.
// The original keeps the list in the storage of IrisPointX; RunIrisClose only reads stale words
// of it after a frame's last point, which changes the scan's run time, not the picture
// (effects.md 7), so the list is a local here.
void show_level_code_digits(Sim& g) {
    constexpr u16 kFirstDigitFrame = 0x11B;
    auto& pickups = g.st.live.pickups;
    std::array<u16, assets::kPickupCount> digits{};   // indices into the placed objects
    std::size_t count = 0;
    for (u16 i = 0; i < assets::kPickupCount; ++i) {
        const u16 digit = frame_number(pickups[i].frame) - kFirstDigitFrame;   // wraps below 11Bh
        if (digit < 16) digits[count++] = i;
    }
    if (count == 0 || count % 4 != 0) return;
    // The original's bubble sort swaps only a strictly smaller X (compared unsigned): a stable sort.
    std::stable_sort(digits.begin(), digits.begin() + static_cast<std::ptrdiff_t>(count),
                     [&](u16 a, u16 b) { return as_unsigned(pickups[a].x) < as_unsigned(pickups[b].x); });
    u8 code_level = g.st.game.current_level;
    if (g.st.game.expert_mode != 0) code_level += 10;
    // The level number is sign-extended from its byte (always below 80h).
    const u16 code = compute_password_code(g, static_cast<i8>(code_level));
    for (std::size_t i = 0; i < count; ++i) {
        const unsigned shift = 12 - 4 * (i % 4);
        pickups[digits[i]].frame = kFirstDigitFrame + ((code >> shift) & 0x0F);
    }
}

// SavePristineTriggerRows: for each rising block, the area it will rise through (its rows plus
// `steps` rows above, `cols` wide) is saved to the pristine bank (one record: the top-left cell,
// the size, then the cells row by row). The block's bank_cursor gets the bank offset of the saved
// bottom row (each record counted with a 4-byte header). The template was copied before, so it
// keeps 0xFFFF there (proximity-trap-residue.md 2).
void save_rising_block_areas(Sim& g) {
    LevelState& lv = g.st.level;
    lv.pristine_block_count = 0;
    u16 bank_offset = 0;   // the original bank's byte offset (NextFreeSegment:0)
    for (assets::ProximityTrigger& block : g.st.live.proximity_triggers) {
        if (block.map_offset == assets::kProximityUnused) continue;
        const u8 rows = block.rows + block.steps;
        const u8 cols = block.cols;
        // A zero count runs its loop 256 times in the original and RestoreSceneryMap then copies
        // 0 bytes per row; no shipped block has one, and none exceeds 256 cells.
        if (rows == 0 || cols == 0 || unsigned{rows} * cols > 256) {
            unreachable_quirk("SavePristineTriggerRows: proximity block outside the pristine record model");
        }
        PristineBlock& saved = lv.pristine_bank[lv.pristine_block_count];
        ++lv.pristine_block_count;
        u16 cell = block.map_offset - block.steps * 256;
        saved.map_offset = cell;
        saved.rows = rows;
        saved.cols = cols;
        bank_offset += 4;
        unsigned n = 0;
        for (unsigned row = 0; row < rows; ++row) {
            for (unsigned col = 0; col < cols; ++col) {
                saved.cells[n++] = lv.map[cell];
                ++cell;
                ++bank_offset;
            }
            cell += 256 - cols;
        }
        block.bank_cursor = bank_offset - cols;
    }
}

// A collectible counted for the level's percentage: a placed pickup with raw frame 6Eh..75h or
// 80h..DBh (items-and-scoring.md 7).
bool is_collectible(u16 frame) { return (frame >= 0x6E && frame <= 0x75) || (frame >= 0x80 && frame <= 0xDB); }

}  // namespace

// LoadSqzFile of a planar picture into the map's memory (the level segment).
void decode_picture_into_map_memory(Sim& g, const assets::IndexedImage& picture, std::size_t offset) {
    std::array<u8, kMapBytes>& seg = g.st.level.map;
    for (unsigned plane = 0; plane < 4; ++plane) {
        for (int y = 0; y < picture.height; ++y) {
            for (int xb = 0; xb < picture.width / 8; ++xb) {
                u8 v = 0;
                for (unsigned b = 0; b < 8; ++b) {
                    if (((picture.at(xb * 8 + static_cast<int>(b), y) >> plane) & 1) != 0) v |= pixel_bit(b);
                }
                const std::size_t pos = offset + plane * kPlaneBytes + static_cast<std::size_t>(y) * kRowBytes + static_cast<std::size_t>(xb);
                if (pos < seg.size()) seg[pos] = v;   // bytes past the segment are lost
            }
        }
    }
}

// LoadLevel.
void load_level(Sim& g, u8 level) {
    GameState& s = g.st;
    s.game.current_level = level;
    // A level after 0Ah (bonus rooms, second parts) keeps half the totals of the level before it,
    // which doubled them; the others start from 0.
    if (level > 0x0A) {
        s.level.level_item_total >>= 1;
        s.level.secret_cell_total >>= 1;
    } else {
        s.level.level_item_total = 0;
        s.level.secret_cell_total = 0;
        s.level.level_items_collected = 0;
        s.level.secret_cells_revealed = 0;
    }
    // LevelFileChar / BackFileChar select the files: g.level_assets(level). The FFh fill of the
    // state block is overwritten by the state block copy below; the render-slot words filled with
    // a leftover byte of the caller's are overwritten by ResetRenderSlots before any read (STATE_MAP open
    // questions): both dead stores.
    const assets::LevelAssets& la = g.level_assets(level);
    s.level.loaded_level = level;

    // LoadSqzFile(LEVELn) + LoadLevelTileSet: MapRows from LevelMapRowsTable[CurrentLevel].
    s.level.map_rows = tables::kLevelMapRowsTable[s.game.current_level];
    if (s.level.map_rows != la.file.map_rows) unreachable_quirk("LoadLevel: level file rows differ from LevelMapRowsTable");
    fill_map_memory(g.st.level, la.file);

    // The level's state block.
    s.level.tables = la.state.tables;
    s.live = la.state.block;

    // The VRAM stash, UNION.SQZ over the level segment, UploadSpriteTiles, the copy-back and the
    // backdrop load leave no game state but the tile cache, which ClassifyTileCache reads.
    overlay_backdrop(g, la.backdrop);
    build_animated_tile_tables(g);
    classify_tile_cache(g, la.file);
    s.life.script_pointer = tables::kLevelWindScript[s.game.current_level];
    s.life.script_frame_counter = 0;
    s.level.checkpoint_x = s.live.header.level_start_x;
    s.level.checkpoint_y = s.live.header.level_start_y;
    rebase_pickup_and_platform_frames(g);
    rebase_spawner_sprite_refs(g);
    apply_secret_tile_patches(g);
    show_level_code_digits(g);
    s.level.block_template = s.live;   // what ResetLevelState restores
    save_rising_block_areas(g);

    u16 collectibles = 0;
    for (const assets::Pickup& pickup : s.live.pickups)
        if (is_collectible(pickup.frame)) ++collectibles;
    s.level.level_item_total += collectibles;
    // Levels 1, 2, 3, 6 and 9 (WarpLevelTable entry not FFh: a second part or a bonus room)
    // double the totals; the level after them halves them again.
    const u8 current = s.game.current_level;
    if (current < 0x0A && tables::kWarpLevelTable[current] != 0xFF) {
        s.level.level_item_total <<= 1;
        s.level.secret_cell_total <<= 1;
    }
    bump_all_slot_generations(g);
    note_level_loaded(g);
}

}  // namespace pre2
