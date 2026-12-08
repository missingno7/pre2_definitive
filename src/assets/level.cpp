#include "assets/level.hpp"

#include <optional>
#include <stdexcept>
#include <string>

#include "assets/error.hpp"
#include "assets/exe_tables.hpp"
#include "assets/pictures.hpp"

namespace pre2::assets {

namespace {

constexpr StateSectionInfo kSections[] = {
    {StateSection::SideTileClass, "SideTileClassTable", 0x0000, 1, 256},
    {StateSection::GroundType, "GroundTypeTable", 0x0100, 1, 256},
    {StateSection::TileFlags, "TileFlagsTable", 0x0200, 1, 256},
    {StateSection::CameraBandTopRow, "CameraBandTopRow", 0x0300, 2, 1},
    {StateSection::LevelStartX, "LevelStartX", 0x0302, 2, 1},
    {StateSection::LevelStartY, "LevelStartY", 0x0304, 2, 1},
    {StateSection::CameraRightLimitCol, "CameraRightLimitCol", 0x0306, 2, 1},
    {StateSection::LevelFlags, "LevelFlags", 0x0308, 1, 1},
    {StateSection::TileForegroundGraphic, "TileForegroundGraphic", 0x0309, 2, 256},
    {StateSection::CaveTriggers, "cave triggers", 0x0509, 7, 20},
    {StateSection::ProximityTriggers, "proximity triggers", 0x0595, 10, 15},
    {StateSection::Entities, "entity list", 0x062B, 1, 2048},
    {StateSection::SpriteBanks, "SpriteBankA/B", 0x0E2B, 2, 2},
    {StateSection::CellChanges, "cell-change records", 0x0E2F, 5, 80},
    {StateSection::TileSolidProps, "TileSolidProps", 0x0FBF, 1, 256},
    {StateSection::EffectSources, "effect sources", 0x10BF, 7, 70},
    {StateSection::TerrainEntities, "terrain entities", 0x12A9, 15, 16},
    {StateSection::Boss, "boss block", 0x1399, 1, 12},
};
static_assert(sizeof(kSections) / sizeof(kSections[0]) == 18);
static_assert(kSections[17].offset + kSections[17].element_size * kSections[17].count == kStateBlockSize);

u16 rd16(std::span<const u8> b, std::size_t o) { return static_cast<u16>(b[o] | b[o + 1] << 8); }

}  // namespace

const StateSectionInfo& state_section_info(StateSection s) { return kSections[static_cast<std::size_t>(s)]; }

std::span<const u8> LevelFile::section(StateSection s) const {
    const StateSectionInfo& i = state_section_info(s);
    return std::span<const u8>(state).subspan(i.offset, i.size());
}

// ---- LevelInfo ---------------------------------------------------------------------------------

LevelInfo level_info(int level) {
    if (level < 0 || level >= kLevelCount) throw std::out_of_range("level id out of range");
    LevelInfo i;
    i.id = level;
    // LoadLevel: LevelFileChar = '1' + level, +7 above '9'.
    int c = '1' + level;
    if (c > '9') c += 7;
    i.file_name = std::string("LEVEL") + static_cast<char>(c) + ".SQZ";
    i.backdrop_id = exe::kBackFileChar[level] - '0';
    i.backdrop_file = std::string("BACK") + static_cast<char>(exe::kBackFileChar[level]) + ".SQZ";
    i.music_slot = exe::kLevelMusicSlot[level];
    i.map_rows = exe::kLevelMapRows[level];
    i.palette = level_palette(level);
    if (level < 10) {
        i.warp_level = exe::kWarpLevel[level];
        i.has_map_node = true;
        i.map_node_x = exe::kMapNode[2 * level];
        i.map_node_y = exe::kMapNode[2 * level + 1];
    }
    for (unsigned k = exe::kScriptFirst[level]; k < exe::kScriptFirst[level + 1]; ++k) {
        i.wind.push_back(WindRecord{exe::kScript[3 * k], exe::kScript[3 * k + 1], exe::kScript[3 * k + 2]});
    }
    return i;
}

// ---- LevelFile ---------------------------------------------------------------------------------

LevelFile decode_level_file(std::span<const u8> d, int map_rows, const std::string& name) {
    if (map_rows <= 0 || map_rows > 256) {
        throw AssetError(AssetError::Kind::Corrupt, name, "invalid map row count");
    }
    const std::size_t map_bytes = static_cast<std::size_t>(map_rows) * kMapColumns;
    if (d.size() < map_bytes + 512) throw AssetError(AssetError::Kind::Corrupt, name, "file shorter than its map");
    LevelFile f;
    f.map_rows = map_rows;
    f.map.assign(d.begin(), d.begin() + static_cast<std::ptrdiff_t>(map_bytes));
    std::size_t n_graphics = 0;
    for (std::size_t t = 0; t < kTileIdCount; ++t) {
        f.tile_index[t] = rd16(d, map_bytes + 2 * t);
        if (f.tile_index[t] < 0x100) ++n_graphics;
    }
    const std::size_t gfx0 = map_bytes + 512;
    const std::size_t block0 = gfx0 + kTileBytes * n_graphics;
    if (block0 + kStateBlockSize != d.size()) {
        throw AssetError(AssetError::Kind::Corrupt, name,
                         "level layout mismatch: " + std::to_string(block0) + " + " + std::to_string(kStateBlockSize) +
                             " != " + std::to_string(d.size()));
    }
    for (std::size_t t = 0; t < kTileIdCount; ++t) {
        if (f.tile_index[t] < 0x100 && f.tile_index[t] >= n_graphics) {
            throw AssetError(AssetError::Kind::Corrupt, name, "tile index refers to a graphic the file does not hold");
        }
    }
    f.graphics.reserve(n_graphics);
    for (std::size_t g = 0; g < n_graphics; ++g) f.graphics.push_back(decode_tile(d.subspan(gfx0 + g * kTileBytes, kTileBytes)));
    f.state.assign(d.begin() + static_cast<std::ptrdiff_t>(block0), d.end());

    const std::span<const u8> s(f.state);
    auto word = [&](StateSection sec) { return rd16(s, state_section_info(sec).offset); };
    f.header.camera_band_top_row = word(StateSection::CameraBandTopRow);
    f.header.start_x = word(StateSection::LevelStartX);
    f.header.start_y = word(StateSection::LevelStartY);
    f.header.camera_right_limit_col = word(StateSection::CameraRightLimitCol);
    f.header.flags = s[state_section_info(StateSection::LevelFlags).offset];
    f.header.sprite_bank_a = rd16(s, state_section_info(StateSection::SpriteBanks).offset);
    f.header.sprite_bank_b = rd16(s, state_section_info(StateSection::SpriteBanks).offset + 2);
    for (std::size_t t = 0; t < kTileIdCount; ++t) {
        f.tile_props.side_class[t] = f.section(StateSection::SideTileClass)[t];
        f.tile_props.ground_type[t] = f.section(StateSection::GroundType)[t];
        f.tile_props.flags[t] = f.section(StateSection::TileFlags)[t];
        f.tile_props.solid_props[t] = f.section(StateSection::TileSolidProps)[t];
        f.tile_props.foreground_graphic[t] = rd16(f.section(StateSection::TileForegroundGraphic), 2 * t);
    }
    return f;
}

// ---- LevelTiles --------------------------------------------------------------------------------

LevelTiles build_level_tiles(const LevelFile& level, const TileSheet& shared, const SpriteSheet* sprites) {
    LevelTiles r;
    std::optional<Tile16> stray;   // UploadSpriteTiles reads FFFFh as sheet graphic FEFFh: wraps into the sprite sheet
    if (sprites) {
        const std::vector<u8> b = sprites->expanded_bytes(kStrayTileSheetOffset, kTileBytes);
        if (b.size() == kTileBytes) stray = decode_tile(b);
    }
    r.graphic.resize(kTileIdCount);
    std::array<bool, kTileIdCount> valid{};

    // LoadLevelTileSet + UploadSpriteTiles: tile id t takes the graphic TileIndexTable[t] names.
    for (std::size_t t = 0; t < kTileIdCount; ++t) {
        const u16 w = level.tile_index[t];
        if (w < 0x100) {
            if (w < level.graphics.size()) {
                r.graphic[t] = level.graphics[w];
                valid[t] = true;
            }
        } else if (w == 0xFFFF) {
            if (stray) {
                r.graphic[t] = *stray;
                valid[t] = true;
            }
        } else if (static_cast<std::size_t>(w - 0x100) < shared.tiles.size()) {
            r.graphic[t] = shared.tiles[static_cast<std::size_t>(w - 0x100)];
            valid[t] = true;
        }
    }

    // ClassifyTileCache: the colour-0 mask of each slot, in tile-id order.
    unsigned mixed = 1;
    for (std::size_t t = 0; t < kTileIdCount; ++t) {
        if (!valid[t]) {
            r.tile_class[t] = kTileTransparent;
            r.grid_dirty = true;
            continue;
        }
        TileMask m;
        u8 all = 0xFF, any = 0;
        for (std::size_t y = 0; y < 16; ++y) {
            for (std::size_t x = 0; x < 16; ++x) {
                if (r.graphic[t].pixels[y * 16 + x] == 0) m.bits[y * 2 + x / 8] = static_cast<u8>(m.bits[y * 2 + x / 8] | (0x80u >> (x % 8)));
            }
        }
        for (u8 b : m.bits) {
            all &= b;
            any |= b;
        }
        if (any == 0) {
            r.tile_class[t] = kTileOpaque;
        } else if (all == 0xFF) {
            r.tile_class[t] = kTileTransparent;
            r.grid_dirty = true;
        } else {
            ++mixed;
            r.tile_class[t] = static_cast<u8>(mixed);
            r.masks.push_back(m);
            r.grid_dirty = true;
        }
    }
    r.mixed_tile_count = static_cast<u8>(mixed);

    // BuildAnimatedTileTables. The original writes the three phase tables (ds:6688h, 6788h, 6888h) and the
    // flag table (ds:6988h) back to back, and a triple's stores land at +1 / +2 of each: replayed on one
    // flat buffer so that a triple at tile id FEh/FFh overlaps the next table exactly as in the original.
    std::array<u8, 0x400> buf{};
    auto put = [&buf](std::size_t at, u8 v) {
        if (at < buf.size()) buf[at] = v;   // stores beyond the tables hit unrelated memory in the original
    };
    for (std::size_t bx = 0; bx < 0x100; ++bx) {
        if (!(level.tile_props.flags[bx] & kTileFlagAnimatedStart)) {
            put(0x000 + bx, static_cast<u8>(bx));
            put(0x100 + bx, static_cast<u8>(bx));
            put(0x200 + bx, static_cast<u8>(bx));
            put(0x300 + bx, 0);
        } else {
            r.anim_visible = true;
            const u8 t0 = static_cast<u8>(bx), t1 = static_cast<u8>(bx + 1), t2 = static_cast<u8>(bx + 2);
            put(0x000 + bx, t0);
            put(0x102 + bx, t0);
            put(0x201 + bx, t0);
            put(0x001 + bx, t1);
            put(0x100 + bx, t1);
            put(0x202 + bx, t1);
            put(0x002 + bx, t2);
            put(0x101 + bx, t2);
            put(0x200 + bx, t2);
            put(0x300 + bx, 1);
            put(0x301 + bx, 1);
            put(0x302 + bx, 1);
            bx += 2;
        }
    }
    for (std::size_t p = 0; p < 3; ++p) {
        for (std::size_t t = 0; t < kTileIdCount; ++t) r.anim_phase[p][t] = buf[p * 0x100 + t];
    }
    for (std::size_t t = 0; t < kTileIdCount; ++t) r.anim_flag[t] = buf[0x300 + t];
    return r;
}

}  // namespace pre2::assets
