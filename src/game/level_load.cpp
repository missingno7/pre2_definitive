// Level load: LoadLevel (MODULE2 cs:3ED6) and the level-load routines of c/render.c
// (LoadLevelTileSet, ClassifyTileCache, BuildAnimatedTileTables, ScrollEffectSources,
// RebaseEntitySpriteRefs, ApplySecretTilePatches, BuildDecorList, SavePristineTriggerRows).
// level-format.md 4..7, proximity-trap-residue.md 2 and 7.4, passwords.md.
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

// ---- the stray cache graphic of TileIndexTable words FFFFh (proximity-trap-residue.md 7.4) ------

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

// UploadSpriteTiles with a TileIndexTable word FFFFh: the 128 bytes at sheet paragraph
// (FEFFh * 8) mod 10000h past TileSheetSegment, i.e. bytes 43.. of frame 19Fh's plane-1 block,
// taken as a tile graphic (bytes 32p..32p+31 = plane p, two bytes per row, bit 7 leftmost).
Tile16 stray_tile_graphic(const assets::SpriteSheet& sheet) {
    const u16 frame = tables::kStrayTileGraphicFrame;
    if (sheet.size() <= frame) unreachable_quirk("stray tile graphic: sprite sheet without frame 19Fh");
    const assets::SpriteFrame& fr = sheet[frame];
    const tables::FrameMetrics& m = tables::kFrameMetrics[frame];
    if (fr.width != m.width || fr.height != m.height) {
        unreachable_quirk("stray tile graphic: sprite sheet frame 19Fh differs from kFrameMetrics");
    }
    const unsigned rb = fr.row_bytes();
    // Byte q of the frame's plane-1 block (colour bit 1 of eight pixels, bit 7 leftmost).
    auto plane1_byte = [&](unsigned q) -> u8 {
        const unsigned row = q / rb;
        const unsigned col = (q % rb) * 8;
        u8 v = 0;
        for (unsigned b = 0; b < 8; ++b) {
            const unsigned x = col + b;
            if (x < fr.width && (fr.at(static_cast<int>(x), static_cast<int>(row)) & 0x02) != 0) v = b8(v | (0x80 >> b));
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
            if ((byte & (0x80 >> b)) != 0) {
                u8& px = t.pixels[row * 16 + half * 8 + b];
                px = b8(px | (1 << plane));
            }
        }
    }
    return t;
}

// ---- the level segment ---------------------------------------------------------------------------

// The 64K of LevelSegment as LoadLevel leaves it. The stash through VRAM 9DC0h and the copy-back
// walk one running offset through the four planes (4 x 6240h bytes, wrapping at 10000h), so every
// byte of the segment gets back the value it had before UNION.SQZ was decoded over it: the
// LoadSqzFile output (level-format.md 7 step 6). That output is the decoded file: the map
// (MapRows x 256), TileIndexTable (256 little-endian words), the file graphics (128 planar bytes
// each: plane 0..3, 16 rows x 2 bytes, bit 7 leftmost) and the 13A5h-byte state block. The
// backdrop load then overwrites it from row MapRows on (overlay_backdrop): unguarded map reads past
// MapRows read backdrop bytes (STATE_MAP open question 3).
// Past the end of the decoded file the segment holds what the decoder's work area and earlier
// loads left there (for the LZSS files the compressed file from offset 11h, one paragraph after
// the allocation; before and beyond it, memory of earlier screens): not part of the decoded
// assets. Value 0 here. The player dies below row MapRows + 1, but everything that goes above the
// map's top (loose pieces, creatures, thrown weapons, the player) asks for a cell of row -1 and
// below, and the 16-bit offset wraps to the segment end: the original reads these leftovers, here
// the sky is empty (docs/DEVIATIONS.md, "Cells above the map").
void fill_level_segment(Sim& g, const assets::LevelFile& file) {
    std::array<u8, kMapBytes>& seg = g.st.level.map;
    seg.fill(0);
    std::size_t pos = 0;
    auto put = [&](u8 v) {
        if (pos < seg.size()) seg[pos] = v;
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
                for (unsigned half = 0; half < 2; ++half) {
                    u8 v = 0;
                    for (unsigned b = 0; b < 8; ++b) {
                        if (((t.pixels[row * 16 + half * 8 + b] >> plane) & 1) != 0) v = b8(v | (0x80 >> b));
                    }
                    put(v);
                }
            }
        }
    }
    for (u8 v : file.state) put(v);
}

// LoadLevel, after the copy-back: LoadSqzFile(BACKn) decodes the backdrop into NextFreeSegment,
// which LoadLevelTileSet left at the variant block (LevelSegment + MapRows * 16, render.c
// LoadLevel "SET_DW(DS_NextFreeSegment, nfs)"): its 32000 planar bytes (plane 0..3, 8000 each,
// 40-byte rows, bit 7 leftmost) overwrite the segment from offset MapRows * 256. Not modelled: the
// word at +2875h, which LoadLevel then overwrites with a word of VRAM A000:2875h (the push/pop of
// ds:[2875h] across the load) - 28h rows past MapRows, beyond any view or map read.
void overlay_backdrop(Sim& g, const assets::IndexedImage& back) {
    decode_picture_into_level_segment(g, back, std::size_t{g.st.level.map_rows} << 8);
}

// ---- tile cache classification -------------------------------------------------------------------

// The graphic UploadSpriteTiles / LoadLevelTileSet put into the cache slot of tile id `t`.
const Tile16& cache_graphic(const Sim& g, const assets::LevelFile& file, const Tile16& stray, unsigned t) {
    const u16 w = file.tile_index[t];
    if (w < 0x100) {
        // LoadLevelTileSet: file graphic w at variant offset 200h + 80h * w.
        if (w >= file.graphics.size()) unreachable_quirk("LoadLevelTileSet: tile word past the file graphics");
        return file.graphics[w];
    }
    if (w == 0xFFFF) return stray;   // quirk: proximity-trap-residue.md 7.4
    const std::vector<Tile16>& shared = g.game_assets().shared_tiles.tiles;
    if (static_cast<std::size_t>(w - 0x100) >= shared.size()) {
        unreachable_quirk("UploadSpriteTiles: tile word past UNION.SQZ (cache graphic from unmodelled memory)");
    }
    return shared[w - 0x100];
}

// ClassifyTileCache (MODULE2 cs:4232): per tile id in order, the colour-0 compare of its cache
// slot: no colour-0 pixel = class 0, all colour 0 = class 1, else the next masked class from
// MixedTileCount + 1 (MixedTileCount starts at 1 and is never read: not state). Classes 1 and
// masked set GridDirtyFlag (never cleared here). PrevCameraCol = AA55h.
void classify_tile_cache(Sim& g, const assets::LevelFile& file) {
    const Tile16 stray = stray_tile_graphic(g.game_assets().sprites);
    u8 mixed_tile_count = 1;
    for (unsigned t = 0; t < assets::kTileIdCount; ++t) {
        const Tile16& gfx = cache_graphic(g, file, stray, t);
        u8 dl = 0xFF;   // AND of the 32 colour-0 mask bytes
        u8 dh = 0x00;   // OR
        for (unsigned row = 0; row < 16; ++row) {
            for (unsigned half = 0; half < 2; ++half) {
                u8 mask = 0;
                for (unsigned b = 0; b < 8; ++b) {
                    if (gfx.pixels[row * 16 + half * 8 + b] == 0) mask = b8(mask | (0x80 >> b));
                }
                dl = b8(dl & mask);
                dh = b8(dh | mask);
            }
        }
        if (dh == 0) {
            g.st.level.tile_class_table[t] = 0;
        } else if (dl == 0xFF) {
            g.st.level.tile_class_table[t] = 1;
            g.st.camera.grid_dirty_flag = 1;
        } else {
            mixed_tile_count = b8(mixed_tile_count + 1);
            g.st.level.tile_class_table[t] = mixed_tile_count;
            g.st.camera.grid_dirty_flag = 1;
        }
    }
    g.st.present.prev_camera_col = 0xAA55;
}

// BuildAnimatedTileTables (MODULE2 cs:42AF): identity phases, and for a tile with TileFlagsTable
// bit 80h the triple (t, t+1, t+2) rotated through the three phase tables; the loop then skips
// the triple. AnimVisibleFlag = 1 when any triple exists.
void build_animated_tile_tables(Sim& g) {
    LevelState& lv = g.st.level;
    u8 dl = 0;
    unsigned bx = 0;
    do {
        if ((lv.tables.tile_flags_table[bx] & 0x80) == 0) {
            lv.anim_phase_tables[0][bx] = b8(static_cast<int>(bx));
            lv.anim_phase_tables[1][bx] = b8(static_cast<int>(bx));
            lv.anim_phase_tables[2][bx] = b8(static_cast<int>(bx));
            lv.anim_tile_flags[bx] = 0;
        } else {
            // quirk: a triple starting at FEh or FFh writes past the 256-byte tables (into the
            // next phase table, AnimTileFlags and IrisPointX); no shipped level has one.
            if (bx > 0xFD) unreachable_quirk("BuildAnimatedTileTables: animated triple past tile FDh");
            dl = 1;
            const u8 t = b8(static_cast<int>(bx));
            const u8 t1 = b8(t + 1);
            const u8 t2 = b8(t + 2);
            lv.anim_phase_tables[0][bx] = t;
            lv.anim_phase_tables[1][bx + 2] = t;
            lv.anim_phase_tables[2][bx + 1] = t;
            lv.anim_phase_tables[0][bx + 1] = t1;
            lv.anim_phase_tables[1][bx] = t1;
            lv.anim_phase_tables[2][bx + 2] = t1;
            lv.anim_phase_tables[0][bx + 2] = t2;
            lv.anim_phase_tables[1][bx + 1] = t2;
            lv.anim_phase_tables[2][bx] = t2;
            lv.anim_tile_flags[bx] = 1;
            lv.anim_tile_flags[bx + 1] = 1;
            lv.anim_tile_flags[bx + 2] = 1;
            bx += 2;
        }
        bx += 1;
    } while ((bx >> 8) == 0);
    g.st.camera.anim_visible_flag = dl;
}

// ---- level fix-ups ---------------------------------------------------------------------------------

// ScrollEffectSources (MODULE2 cs:414D): every used effect source and terrain entity
// frame += 35h - SpriteBankA (the file value; RebaseEntitySpriteRefs resets it afterwards).
void scroll_effect_sources(Sim& g) {
    const u16 dx = g.st.live.sprite_banks.sprite_bank_a;
    for (assets::EffectSource& s : g.st.live.effect_sources) {
        if (s.frame != 0xFFFF) s.frame = w16(s.frame - dx + 0x35);
    }
    for (assets::TerrainEntity& t : g.st.live.terrain_entities) {
        if (t.sprite != 0xFFFF) t.sprite = w16(t.sprite - dx + 0x35);
    }
}

// RebaseEntitySpriteRefs (MODULE2 cs:4182): unless SpriteBankA is FFFFh, each entity sprite word
// >= SpriteBankB moves to 138h + (w - B), else >= SpriteBankA to 35h + (w - A) (unsigned);
// then SpriteBankA = 35h, SpriteBankB = 138h. The original walks the arena while the stride byte
// is <= 32h; the parsed list ends at the first stride >= 32h (FFh in every shipped file).
void rebase_entity_sprite_refs(Sim& g) {
    assets::LevelBlock& live = g.st.live;
    const u16 dx = live.sprite_banks.sprite_bank_a;
    const u16 bx = live.sprite_banks.sprite_bank_b;
    if (dx != 0xFFFF) {
        for (u16 i = 0; i < live.entities.count; ++i) {
            assets::Entity& e = live.entities.records[i];
            u16 ax = e.sprite;
            if (ax == 0xFFFF) continue;
            if (ax >= bx) {
                ax = w16(ax - bx + 0x138);
                e.sprite = ax;
            } else if (ax >= dx) {
                ax = w16(ax - dx + 0x35);
                e.sprite = ax;
            }
        }
    }
    live.sprite_banks.sprite_bank_a = 0x35;
    live.sprite_banks.sprite_bank_b = 0x138;
}

// ApplySecretTilePatches (MODULE2 cs:3EAD): each used cell-change record puts its camouflage tile
// into the map and keeps the map's tile in +1; SecretCellTotal += the used count.
void apply_secret_tile_patches(Sim& g) {
    u16 dx = 0;
    for (assets::CellChange& c : g.st.live.cell_changes) {
        const u16 cell = c.cell;
        if (cell == 0xFFFF) continue;
        dx = w16(dx + 1);
        const u8 al = c.camouflage_tile;
        const u8 old = g.st.level.map[cell];
        g.st.level.map[cell] = al;
        c.saved_tile = old;
    }
    g.st.level.secret_cell_total = w16(g.st.level.secret_cell_total + dx);
}

// BuildDecorList (MODULE2 cs:40BD): the effect sources with (frame & 1FFFh) in 11Bh..12Ah (the
// password digit glyphs) sorted by X (bubble passes over the count - 1 adjacent pairs, unsigned,
// equal X keep their order); each group of four gets frames 11Bh + the nibbles of
// ComputePasswordCode(CurrentLevel (+0Ah in expert mode), cbw), top nibble first. Nothing when
// the count is 0 or not a multiple of four.
// The original keeps the pointer list at ds:6A88 (IrisPointX); RunIrisClose only reads stale
// words of it after a frame's last point, which changes the scan's run time, not the picture
// (effects.md 7), so the list is a local here.
void build_decor_list(Sim& g) {
    std::array<u16, assets::kEffectSourceCount> list{};   // effect source indices
    u16 bp = 0;
    for (u16 i = 0; i < assets::kEffectSourceCount; ++i) {
        const u16 ax = w16((g.st.live.effect_sources[i].frame & 0x1FFF) - 0x11B);
        if (ax <= 0x0F) {
            list[bp] = i;
            bp = w16(bp + 1);
        }
    }
    if (bp == 0 || (bp & 3) != 0) return;
    u16 swaps = 0;
    do {
        swaps = 0;
        for (u16 p = 0; p + 1 < bp; ++p) {
            const u16 a = list[p];
            const u16 b = list[p + 1];
            if (g.st.live.effect_sources[b].x < g.st.live.effect_sources[a].x) {
                list[p] = b;
                list[p + 1] = a;
                swaps = w16(swaps + 1);
            }
        }
    } while (swaps != 0);
    u8 al = g.st.game.current_level;
    if (g.st.game.expert_mode != 0) al = b8(al + 0x0A);
    const u16 code = compute_password_code(g, sx8(al));
    u16 si = 0;
    while (bp != 0) {
        u16 dx = code;
        for (unsigned k = 0; k < 4; ++k) {
            const u16 target = list[si];
            si = w16(si + 1);
            const u16 nib = (dx >> 12) & 0x0F;
            g.st.live.effect_sources[target].frame = w16(0x11B + nib);
            dx = w16(dx << 4);
        }
        bp = w16(bp - 4);
    }
}

// SavePristineTriggerRows (MODULE2 cs:41CA): for each used proximity trigger, the rectangle from
// its top-left cell - steps rows, rows + steps high and cols wide, goes to the pristine bank as
// one record (header word dest, word rows | cols << 8, then the cells row by row); the live
// record's +6 gets the bank offset of the saved bottom row (di - cols). The template was copied
// before, so it keeps FFFFh there (proximity-trap-residue.md 2).
void save_pristine_trigger_rows(Sim& g) {
    LevelState& lv = g.st.level;
    lv.pristine_block_count = 0;
    u16 di = 0;   // bank byte offset: the original bank at NextFreeSegment:0
    for (assets::ProximityTrigger& r : g.st.live.proximity_triggers) {
        if (r.map_offset == 0xFFFF) continue;
        u16 si = w16(r.map_offset - (r.steps << 8));
        const u8 dl = b8(r.rows + r.steps);
        const u8 dh = r.cols;
        // A zero count runs its loop 256 times in the original and RestoreSceneryMap then copies
        // CH:CL = 0 bytes per row; no shipped trap has one, and none exceeds 256 cells.
        if (dl == 0 || dh == 0 || static_cast<unsigned>(dl) * dh > 256) {
            unreachable_quirk("SavePristineTriggerRows: proximity block outside the pristine record model");
        }
        PristineBlock& blk = lv.pristine_bank[lv.pristine_block_count];
        lv.pristine_block_count = b8(lv.pristine_block_count + 1);
        blk.map_offset = si;
        blk.rows = dl;
        blk.cols = dh;
        di = w16(di + 4);
        unsigned n = 0;
        u8 rows = dl;
        do {
            u8 al = dh;
            do {
                blk.cells[n++] = lv.map[si];
                si = w16(si + 1);
                di = w16(di + 1);
                al = b8(al - 1);
            } while (al != 0);
            si = w16(si - dh + 0x100);
            rows = b8(rows - 1);
        } while (rows != 0);
        r.bank_cursor = w16(di - dh);
    }
}

}  // namespace

// LoadLevel (MODULE2 cs:3ED6).
void decode_picture_into_level_segment(Sim& g, const assets::IndexedImage& picture, std::size_t offset) {
    std::array<u8, kMapBytes>& seg = g.st.level.map;
    for (int plane = 0; plane < 4; ++plane) {
        for (int y = 0; y < picture.height; ++y) {
            for (int xb = 0; xb < picture.width / 8; ++xb) {
                u8 v = 0;
                for (int b = 0; b < 8; ++b) {
                    if (((picture.at(xb * 8 + b, y) >> plane) & 1) != 0) v = b8(v | (0x80 >> b));
                }
                const std::size_t pos = offset + static_cast<std::size_t>(plane) * 8000 + static_cast<std::size_t>(y) * 40 +
                                        static_cast<std::size_t>(xb);
                if (pos < seg.size()) seg[pos] = v;
            }
        }
    }
}

void load_level(Sim& g, u8 level) {
    GameState& s = g.st;
    s.game.current_level = level;
    if (level > 0x0A) {
        s.level.level_item_total = w16(s.level.level_item_total >> 1);
        s.level.secret_cell_total = w16(s.level.secret_cell_total >> 1);
    } else {
        s.level.level_item_total = 0;
        s.level.secret_cell_total = 0;
        s.level.level_items_collected = 0;
        s.level.secret_cells_revealed = 0;
    }
    // LevelFileChar / BackFileChar select the files: g.level_assets(level). The FFh fill of
    // 7E5Eh..9202h is overwritten by the state block copy below; the 40Bh render-slot words with
    // the caller's AH are overwritten by ResetRenderSlots before any read (STATE_MAP open
    // questions): both dead stores.
    const assets::LevelAssets& la = g.level_assets(level);
    s.level.loaded_level = level;

    // LoadSqzFile(LEVELn) + LoadLevelTileSet: MapRows from LevelMapRowsTable[CurrentLevel].
    s.level.map_rows = tables::kLevelMapRowsTable[s.game.current_level];
    if (s.level.map_rows != la.file.map_rows) unreachable_quirk("LoadLevel: level file rows differ from LevelMapRowsTable");
    fill_level_segment(g, la.file);

    // The state block 7E5Eh..9202h (copy_words / copy_bytes from the variant block).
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
    scroll_effect_sources(g);
    rebase_entity_sprite_refs(g);
    apply_secret_tile_patches(g);
    build_decor_list(g);
    s.level.block_template = s.live;   // rep movsb 815Eh -> 9203h
    save_pristine_trigger_rows(g);

    // Collectible pick-ups: raw frame word in 6Eh..75h or 80h..DBh.
    u16 decor = 0;
    for (const assets::EffectSource& src : s.live.effect_sources) {
        const u16 w = src.frame;
        if (w == 0xFFFF) continue;
        if (w < 0x6E) continue;
        if (w > 0xDB) continue;
        if (w >= 0x80) {
            decor = w16(decor + 1);
            continue;
        }
        if (w > 0x75) continue;
        decor = w16(decor + 1);
    }
    s.level.level_item_total = w16(s.level.level_item_total + decor);
    const u8 lv2 = s.game.current_level;
    if (lv2 < 0x0A && tables::kWarpLevelTable[lv2] != 0xFF) {
        s.level.level_item_total = w16(s.level.level_item_total << 1);
        s.level.secret_cell_total = w16(s.level.secret_cell_total << 1);
    }
    bump_all_slot_generations(g);
    note_level_loaded(g);
}

}  // namespace pre2
