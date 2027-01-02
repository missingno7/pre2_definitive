// The cells around a level's map (assets::level_cells), and with the game data: the cell that the
// original's unset ceiling pointer names is open wherever a low ceiling can ask for it.
#include <array>
#include <cstdio>
#include <memory>
#include <vector>

#include "assets/level.hpp"
#include "assets/source.hpp"
#include "game/level.hpp"
#include "game/sim.hpp"
#include "game/state.hpp"
#include "game/tables/physics.hpp"

namespace {

int check_ceiling_push_cell(const char* data) {
    using namespace pre2;
    constexpr u16 cell = cell_at(i16{0x5651}, static_cast<i16>(0xB957));
    const assets::FolderSource source(data);
    const assets::AssetStore store(source);
    auto state = std::make_unique<GameState>();
    auto output = std::make_unique<StepOutput>();
    SimAssets sim_assets{&store.assets()};
    const GameConfig config;
    Sim sim{*state, sim_assets, config, *output};
    for (u8 level = 0; level < kLevelCount; ++level) {
        const auto loaded = store.load_level(level);
        sim_assets.levels[level] = &loaded;
        load_level(sim, level);
        const u8 tile = state->level.tile_at(cell);
        const auto& tile_tables = state->level.tables;
        bool low_ceiling = false;
        for (u8 flags : tile_tables.tile_flags_table)
            low_ceiling |= tables::kCeilingTileHandlers[flags & assets::kTileFlagCeilingMask] ==
                           tables::TileHandler::LowCeiling;
        for (u8 ground : tile_tables.ground_type_table)
            low_ceiling |= tables::kGroundTileHandlers[ground] == tables::TileHandler::LowCeiling;
        for (u8 side : tile_tables.side_tile_class_table)
            low_ceiling |= tables::kSideTileHandlers[side] == tables::TileHandler::LowCeiling;
        if (!low_ceiling) continue;
        bool stable = tile_tables.side_tile_class_table[tile] == 0 &&
                      (tile_tables.tile_flags_table[tile] & assets::kTileFlagDip) == 0;
        stable &= cell < loaded.file.map.size() + 32000;
        for (const auto& change : state->level.block_template.cell_changes)
            stable &= change.cell != cell;
        for (unsigned index = 0; index < state->level.pristine_block_count; ++index) {
            const auto& saved = state->level.pristine_bank[index];
            for (unsigned row = 0; row < saved.rows; ++row)
                for (unsigned column = 0; column < saved.cols; ++column)
                    stable &= static_cast<u16>(saved.map_offset + row * 256 + column) != cell;
        }
        if (!stable) {
            std::printf("FAIL: the ceiling-push cell can be solid or change in level %02X\n", level);
            return 1;
        }
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 2) return check_ceiling_push_cell(argv[1]);
    using pre2::u8;
    // Level file bytes never repeat the picture's: odd and even.
    std::vector<u8> level(40000), picture(32000);
    for (std::size_t i = 0; i < level.size(); ++i) level[i] = static_cast<u8>(i * 7 | 1);
    for (std::size_t i = 0; i < picture.size(); ++i) picture[i] = static_cast<u8>(i * 6 & 0xFE);
    for (const int rows : {20, 173}) {   // the level file ends behind the picture, or the picture at the last cell
        const std::vector<u8> cells = pre2::assets::level_cells(level, picture, rows);
        const std::size_t map = static_cast<std::size_t>(rows) * 256;
        if (cells.size() != pre2::kMapBytes) return 1;
        for (std::size_t i = 0; i < cells.size(); ++i) {
            const u8 expected = i >= map && i < map + picture.size() ? picture[i - map] : i < level.size() ? level[i] : u8{0};
            if (cells[i] == expected) continue;
            std::printf("FAIL: with %d rows cell %05zX is %02X, expected %02X\n", rows, i, cells[i], expected);
            return 1;
        }
    }
    return 0;
}
