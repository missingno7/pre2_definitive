// Level load: LoadLevel and the level-load routines of c/render.c (LoadLevelTileSet,
// ClassifyTileCache, BuildAnimatedTileTables, ScrollEffectSources, RebaseEntitySpriteRefs,
// ApplySecretTilePatches, BuildDecorList, SavePristineTriggerRows).
// level-format.md 4..7, proximity-trap-residue.md 2 and 7.4, passwords.md.
#include <algorithm>
#include <array>
#include <cstddef>

#include "assets/level.hpp"
#include "core/trap.hpp"
#include "game/effects.hpp"
#include "game/level.hpp"
#include "game/level_internal.hpp"
#include "game/sim.hpp"
#include "game/tables/level.hpp"

namespace pre2 {
namespace {

// ---- level fix-ups ---------------------------------------------------------------------------------

// Original: ScrollEffectSources. Every placed pickup and platform frame moves from bank A's file numbering
// to frame 35h (the plain difference: frames of bank B move by the same amount; RebaseEntity-
// SpriteRefs resets SpriteBankA afterwards).
void rebase_pickup_and_platform_frames(Sim& g) {
    const auto& banks = g.st.live.sprite_banks;
    for (assets::Pickup& pickup : g.st.live.pickups) {
        if (!pickup.is_unused()) pickup.frame = banks.pickup_or_platform_frame(pickup.frame);
    }
    for (assets::Platform& platform : g.st.live.platforms) {
        if (!platform.is_free()) platform.sprite = banks.pickup_or_platform_frame(platform.sprite);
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
            if (sprite >= bank_b) spawner.sprite = sprite - bank_b + assets::kLevelSpriteBankB;
            else if (sprite >= bank_a) spawner.sprite = sprite - bank_a + assets::kLevelSpriteBankA;
        }
    }
    live.sprite_banks = assets::SpriteBanks{};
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
        const u8 rows = block.saved_rows();
        const u8 cols = block.cols;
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

    s.level.map_rows = la.file.map_rows;
    std::ranges::copy(la.cells, s.level.map.begin());

    // The level's state block.
    s.level.tables = la.state.tables;
    s.live = la.state.block;

    // The asset loader resolves graphics and tile animation once. Retain the original view's
    // initial redraw state when this level becomes active.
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
