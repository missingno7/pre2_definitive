// fill_map_memory on a level whose file graphics outlast the backdrop: the segment must hold
// what the code before batch 4 wrote (the map, TileIndexTable, every file graphic in the planar
// layout, the state block). No shipped level has that many graphics, so the level is synthesised:
// 20 map rows and 256 graphics put the last ones past MapRows * 256 + 32000, where the backdrop
// ends.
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

using pre2::u8;
using pre2::u16;

// The fill as it was before batch 4 (commit 9937293^, game/level_load.cpp), kept as the reference.
u8 reference_plane_byte(const pre2::assets::Tile16& t, unsigned plane, unsigned row, unsigned half) {
    u8 v = 0;
    for (unsigned b = 0; b < 8; ++b) {
        if (((t.pixels[row * 16 + half * 8 + b] >> plane) & 1) != 0) v |= static_cast<u8>(0x80u >> b);
    }
    return v;
}

void reference_fill(std::array<u8, pre2::kMapBytes>& seg, const pre2::assets::LevelFile& file) {
    seg.fill(0);
    std::size_t pos = 0;
    auto put = [&](unsigned byte) {
        if (pos < seg.size()) seg[pos] = static_cast<u8>(byte);
        ++pos;
    };
    for (u8 v : file.map) put(v);
    for (u16 w : file.tile_index) {
        put(w & 0xFF);
        put(w >> 8);
    }
    for (const pre2::assets::Tile16& t : file.graphics) {
        for (unsigned plane = 0; plane < 4; ++plane) {
            for (unsigned row = 0; row < 16; ++row) {
                for (unsigned half = 0; half < 2; ++half) put(reference_plane_byte(t, plane, row, half));
            }
        }
    }
    for (u8 v : file.state) put(v);
}

// A small linear congruential generator: the test data is arbitrary but fixed.
struct Lcg {
    unsigned s = 12345;
    unsigned next() {
        s = s * 1103515245u + 12345u;
        return (s >> 16) & 0x7FFF;
    }
};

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
    constexpr int kMapRows = 20;
    constexpr std::size_t kGraphics = 256;
    constexpr std::size_t kBackdropBytes = 32000;
    constexpr std::size_t kStateBytes = 4096;

    Lcg rng;
    pre2::assets::LevelFile file;
    file.map_rows = kMapRows;
    file.map.resize(static_cast<std::size_t>(kMapRows) * 256);
    for (u8& v : file.map) v = static_cast<u8>(rng.next());
    for (u16& w : file.tile_index) w = static_cast<u16>(rng.next() * 3);
    file.graphics.resize(kGraphics);
    for (pre2::assets::Tile16& t : file.graphics) {
        for (u8& p : t.pixels) p = static_cast<u8>(rng.next() & 0x0F);
    }
    file.state.resize(kStateBytes);
    for (u8& v : file.state) v = static_cast<u8>(rng.next());

    const std::size_t backdrop_end = file.map.size() + kBackdropBytes;
    const std::size_t graphics_end = file.map.size() + 2 * file.tile_index.size() + 128 * kGraphics;
    if (graphics_end <= backdrop_end) {
        std::printf("FAIL: the synthesised graphics end at %zu, inside the backdrop (%zu)\n", graphics_end, backdrop_end);
        return 1;
    }

    auto state = std::make_unique<pre2::GameState>();
    pre2::fill_map_memory(state->level, file);
    auto expected = std::make_unique<std::array<u8, pre2::kMapBytes>>();
    reference_fill(*expected, file);

    unsigned failures = 0;
    for (std::size_t i = 0; i < pre2::kMapBytes; ++i) {
        if (state->level.map[i] == (*expected)[i]) continue;
        if (failures < 10) std::printf("FAIL: segment byte %05zX is %02X, expected %02X\n", i, state->level.map[i], (*expected)[i]);
        ++failures;
    }
    if (failures != 0) {
        std::printf("%u bytes differ\n", failures);
        return 1;
    }
    std::printf("level segment: %zu graphic bytes past the backdrop, all %zu bytes equal the reference\n", graphics_end - backdrop_end,
                pre2::kMapBytes);
    return 0;
}
