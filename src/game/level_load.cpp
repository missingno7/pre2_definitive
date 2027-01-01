// Level load: LoadLevel and the level-load routines of c/render.c (LoadLevelTileSet,
// ClassifyTileCache, BuildAnimatedTileTables, ScrollEffectSources, RebaseEntitySpriteRefs,
// ApplySecretTilePatches, BuildDecorList, SavePristineTriggerRows).
// level-format.md 4..7, proximity-trap-residue.md 2 and 7.4, passwords.md.
#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

#include "assets/level.hpp"
#include "core/trap.hpp"
#include "game/effects.hpp"
#include "game/level.hpp"
#include "game/level_internal.hpp"
#include "game/sim.hpp"
#include "game/tables/level.hpp"

namespace pre2 {
namespace {

using assets::Tile16;

// Planar graphics: a byte holds one bit-plane of eight pixels, the leftmost in bit 7. A planar
// picture is four planes of 8000 bytes, 40 bytes a row.
constexpr u8 pixel_bit(unsigned b) { return static_cast<u8>(0x80u >> b); }
constexpr std::size_t kPlaneBytes = 8000;
constexpr std::size_t kRowBytes = 40;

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

// Save the block and the rows it will rise into so respawn can restore them. The original also
// writes a fill cursor here, but the next reset restores the level file's cursor before gameplay
// can read the saved one (proximity-trap-residue.md, section 2).
void save_rising_block_areas(Sim& g) {
    LevelState& lv = g.st.level;
    lv.pristine_block_count = 0;
    for (const assets::ProximityTrigger& block : g.st.live.proximity_triggers) {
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
        unsigned n = 0;
        for (unsigned row = 0; row < rows; ++row) {
            for (unsigned col = 0; col < cols; ++col) {
                saved.cells[n++] = lv.map[cell];
                ++cell;
            }
            cell += 256 - cols;
        }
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
    if (level >= kLevelCount) unreachable_quirk("LoadLevel: CurrentLevel beyond the 16 levels");
    GameState& s = g.st;
    s.game.current_level = level;
    if (keeps_half_of_previous_totals(level)) {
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

    // The asset loader resolves graphics and tile animation once. Retain the original view's
    // initial redraw state when this level becomes active.
    overlay_backdrop(g, la.backdrop);
    s.level.anim_phase_tables = la.tiles.anim_phase;
    s.level.anim_tile_flags = la.tiles.anim_flag;
    s.level.tile_class_table = la.tiles.tile_class;
    s.tile_view.animated_tiles_in_view = la.tiles.anim_visible;
    if (la.tiles.grid_dirty) s.tile_view.overlay_tiles_in_view = 1;
    s.tile_view.prev_camera_col = kRedrawRequestAtLoad;
    s.life.wind = WindLife{tables::kLevelWindScript[s.game.current_level], 0};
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
    if (doubles_percent_totals(s.game.current_level)) {
        s.level.level_item_total <<= 1;
        s.level.secret_cell_total <<= 1;
    }
    bump_all_slot_generations(g);
    note_level_loaded(g);
}

}  // namespace pre2
