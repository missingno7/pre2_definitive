// Level files LEVEL1..LEVELG and everything LoadLevel derives from them (level-format.md).
#pragma once

#include <array>
#include <span>
#include <string>
#include <vector>

#include "assets/level_records.hpp"
#include "assets/sprites.hpp"
#include "assets/tiles.hpp"
#include "assets/types.hpp"

namespace pre2::assets {

constexpr int kLevelCount = 16;                    // level ids 0..15 = LEVEL1..9, LEVELA..LEVELG
constexpr int kMapColumns = 256;                   // the map is always 256 columns wide
constexpr std::size_t kStateBlockSize = 0x13A5;    // 5029 bytes after the tile graphics
// kTileIdCount: level_records.hpp

// ---- per-level static data of the program image ------------------------------------------------

// One record of the wind script (UpdateWindAndFlakes; level-format.md 1.2). Only level 15 has any.
struct WindRecord {
    u16 time;        // ScriptFrameCounter threshold
    u16 increment;
    u16 limit;
};

struct LevelInfo {
    int id = 0;                    // CurrentLevel 0..15
    std::string file_name;         // "LEVEL1.SQZ" .. "LEVELG.SQZ"
    std::string backdrop_file;     // "BACK0.SQZ" .. "BACK5.SQZ" (BackFileCharTable)
    int backdrop_id = 0;           // 0..5
    u8 music_slot = 0;             // LevelMusicSlot: resource slot of the level's .TRK module
    u8 map_rows = 0;               // LevelMapRowsTable (12..173)
    Palette palette;               // LevelPaletteTable block, 16 entries, 6-bit
    u8 warp_level = 0xFF;          // WarpLevelTable (levels 0..9; 0xFF = none / not applicable)
    bool has_map_node = false;     // levels 0..9
    u16 map_node_x = 0, map_node_y = 0;   // MapNodeTable: world-map marker pixel position
    std::vector<WindRecord> wind;  // LevelScriptTable (empty except level 15)
};

// Throws std::out_of_range for an id outside 0..15.
LevelInfo level_info(int level);

// ---- the decoded level file --------------------------------------------------------------------

// Sections of the state block (block offsets; level-format.md section 5).
enum class StateSection {
    SideTileClass,        // 256 x u8
    GroundType,           // 256 x u8
    TileFlags,            // 256 x u8
    CameraBandTopRow,     // u16
    LevelStartX,          // u16
    LevelStartY,          // u16
    CameraRightLimitCol,  // u16
    LevelFlags,           // u8
    TileForegroundGraphic,// 256 x u16
    CaveTriggers,         // 20 x 7
    ProximityTriggers,    // 15 x 10
    Entities,             // up to 2048 bytes, variable stride records ending with a stride byte > 32h (FFh in files)
    SpriteBanks,          // 2 x u16 (SpriteBankA, SpriteBankB)
    CellChanges,          // 80 x 5
    TileSolidProps,       // 256 x i8
    EffectSources,        // 70 x 7
    TerrainEntities,      // 16 x 15
    Boss,                 // 12 bytes
};

struct StateSectionInfo {
    StateSection id;
    const char* name;
    u16 offset;           // byte offset inside the state block
    u16 element_size;
    u16 count;
    constexpr std::size_t size() const { return static_cast<std::size_t>(element_size) * count; }
};

const StateSectionInfo& state_section_info(StateSection s);

// TileFlagsTable bits (level-format.md 4.1).
constexpr u8 kTileFlagCeilingHandler = 0x0F;   // ceiling handler index
constexpr u8 kTileFlagWallSolid = 0x10;
constexpr u8 kTileFlagDipping = 0x20;
// 40h foreground: kTileFlagForeground (level_records.hpp), redrawn over sprites with TileForegroundGraphic
constexpr u8 kTileFlagAnimatedStart = 0x80;    // first tile of an animated triple

// The scalar words of the state block (level-format.md 5.1).
struct LevelFileHeader {
    u16 camera_band_top_row = 0;
    u16 start_x = 0;
    u16 start_y = 0;           // bottom anchor
    u16 camera_right_limit_col = 0;
    u8 flags = 0;
    u16 sprite_bank_a = 0;
    u16 sprite_bank_b = 0;
};

// The five per-tile property tables of the state block, indexed by tile id (level-format.md 4.1).
struct TileProperties {
    std::array<u8, kTileIdCount> side_class{};
    std::array<u8, kTileIdCount> ground_type{};
    std::array<u8, kTileIdCount> flags{};
    std::array<u8, kTileIdCount> solid_props{};        // signed bytes (sign-extended at the point of use)
    std::array<u16, kTileIdCount> foreground_graphic{};   // graphic number in FRONT.SQZ; meaningful with kTileFlagForeground
};

// The TileIndexTable word of a tile id the level does not use.
inline constexpr u16 kUnusedTileIndex = 0xFFFF;

// A level file exactly as stored (level-format.md 3), decoded but not interpreted beyond the
// tile graphics. All entity/trigger/effect/terrain/boss data stays in `state` (raw bytes).
struct LevelFile {
    int map_rows = 0;
    std::vector<u8> map;                       // map_rows * 256 tile ids, cell = row * 256 + column
    std::array<u16, kTileIdCount> tile_index{};// TileIndexTable: < 0x100 file graphic, 0x100.. UNION graphic - 0x100, kUnusedTileIndex
    std::vector<Tile16> graphics;              // the N file tile graphics
    std::vector<u8> state;                     // kStateBlockSize bytes, see StateSection
    LevelFileHeader header;
    TileProperties tile_props;

    // Bytes of one section of the state block.
    std::span<const u8> section(StateSection s) const;
};

// Splits a decoded LEVEL file; `map_rows` comes from LevelMapRowsTable. Throws AssetError(Corrupt)
// when the size does not equal rows*256 + 512 + 128*N + kStateBlockSize. `file_name` is for messages.
LevelFile decode_level_file(std::span<const u8> decoded, int map_rows, const std::string& file_name);

// ---- what LoadLevel derives from the graphics --------------------------------------------------

// Transparency class of a tile (ClassifyTileCache). A value >= 2 is a "masked" class whose colour-0
// mask is LevelTiles::masks[class - 2]; classes are numbered in tile-id order starting at 2.
constexpr u8 kTileOpaque = 0;        // no pixel is colour 0
constexpr u8 kTileTransparent = 1;   // every pixel is colour 0

// The colour-0 mask of a masked tile: 16 rows x 2 bytes, bit 7 of the first byte of a row = leftmost
// pixel, bit set = the pixel is colour 0. Layout kept from the original because the drawing
// code combines it with whole 16-bit rows.
struct TileMask {
    std::array<u8, 32> bits{};
    friend bool operator==(const TileMask&, const TileMask&) = default;
};

struct LevelTiles {
    // graphic[t] = pixels of tile id t: TileIndexTable[t] < 100h -> file graphic, else UNION graphic - 100h.
    // 0xFFFF is read like any word >= 0x100 and lands on the stray graphic (kStrayTileSheetOffset): the 128
    // bytes at that offset of the expanded sprite sheet, decoded as any tile; it is classified (and may take a
    // masked class) like every other tile. This needs the sprite sheet: build_level_tiles without one (or a
    // UNION index beyond the sheet) leaves the id blank (all colour 0, kTileTransparent), which no map cell uses.
    std::vector<Tile16> graphic;                 // 256 entries
    std::array<u8, kTileIdCount> tile_class{};   // TileClassTable
    std::vector<TileMask> masks;                 // one per masked class, in class order
    u8 mixed_tile_count = 1;                     // MixedTileCount: 1 + masks.size()
    bool grid_dirty = false;                     // GridDirtyFlag: any transparent or masked tile exists

    // Animated triples (BuildAnimatedTileTables). phase[p][t] is the tile id drawn in animation phase p
    // for tile id t; anim_flag[t] is 1 for all three members of a triple (AnimTileFlags).
    std::array<std::array<u8, kTileIdCount>, 3> anim_phase{};
    std::array<u8, kTileIdCount> anim_flag{};
    bool anim_visible = false;                   // AnimVisibleFlag: any triple exists
};

// Byte offset in the expanded sprite sheet (SpriteSheet::expanded_bytes) of the stray tile graphic every
// TileIndexTable word 0xFFFF resolves to (proximity-trap-residue.md 7.4): byte 43 of frame 19Fh's plane-1 block.
constexpr std::size_t kStrayTileSheetOffset = 0x27E20;

// ClassifyTileCache + BuildAnimatedTileTables over the level's graphics. `shared` is UNION.SQZ, `sprites`
// the decoded SPRITES.SQZ (source of the stray graphic of 0xFFFF ids; nullptr = none, such ids stay blank).
// Pure function: usable for a level constructed without files.
LevelTiles build_level_tiles(const LevelFile& level, const TileSheet& shared, const SpriteSheet* sprites = nullptr);

// ---- typed state block ---------------------------------------------------------------------------

// Parses level.state (kStateBlockSize bytes) section by section into the typed records of level_records.hpp.
// Returns the file's values (no LoadLevel run-time fix-ups). Throws AssetError(Corrupt) with the
// offending record and byte offsets when the block is malformed (wrong size, entity list that runs
// past the arena or whose record does not fit its kind).
LevelStateBlock parse_level_state(const LevelFile& level);

// ---- the loaded level --------------------------------------------------------------------------

struct LevelAssets {
    LevelInfo info;
    LevelFile file;
    LevelTiles tiles;
    IndexedImage backdrop;   // 320x200 BACKn picture (no palette of its own: info.palette)
    LevelStateBlock state;   // parse_level_state(file)
};

}  // namespace pre2::assets
