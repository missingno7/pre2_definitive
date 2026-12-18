// The state block of a decoded LEVELn.SQZ (13A5h bytes, copied by LoadLevel to DATA 7E5Eh..9202h)
// as typed records. level-format.md section 5; record layouts include/RECORDS.INC; per-kind entity
// parameters entities.md section 3, enemies.md, entity-kinds.json.
//
// The asset loader fills a LevelStateBlock. GameState keeps the three tile tables and a template
// copy of the LevelBlock (815Eh..9202h, LoadLevel step 9) per level, and a live LevelBlock that
// ResetLevelState restores from the template at every level start and respawn.
//
// Bytes no routine reads are not kept (unresolved.md N5): proximity trigger +9, the trailing
// bytes of terrain records, kind-12 entity +0Eh.
#pragma once

#include <array>
#include <cstddef>
#include <variant>

#include "core/int.hpp"

namespace pre2::assets {

inline constexpr std::size_t kTileIdCount = 256;

// ---- tile tables 7E5Eh..815Dh (class L: loaded, never restored from the template) -----------

struct LevelTileTables {
    std::array<u8, kTileIdCount> side_tile_class_table{};  // SideTileClassTable 7E5E: 0, 1, 2 (SideTileHandlers)
    std::array<u8, kTileIdCount> ground_type_table{};      // GroundTypeTable 7F5E: 0..6 (GroundTileHandlers)
    std::array<u8, kTileIdCount> tile_flags_table{};       // TileFlagsTable 805E: 0Fh ceiling, 10h, 20h, 40h, 80h
};

inline constexpr u8 kTileFlagCeilingMask = 0x0F;
inline constexpr u8 kTileFlagWallImpact = 0x10;
inline constexpr u8 kTileFlagDip = 0x20;
inline constexpr u8 kTileFlagForeground = 0x40;
inline constexpr u8 kTileFlagAnimStart = 0x80;

// ---- header 815Eh..8166h (level-format.md 5.1) ---------------------------------------------

struct LevelHeader {
    u16 camera_band_top_row = 0;    // CameraBandTopRow 815E: map row
    u16 level_start_x = 0;          // LevelStartX 8160: pixels
    u16 level_start_y = 0;          // LevelStartY 8162: pixels, bottom anchor
    u16 camera_right_limit_col = 0; // CameraRightLimitCol 8164: tile column (TryCaveTrigger writes EC)
    u8 level_flags = 0;             // LevelFlags 8166: bit 0 dead zone, 1 no h-follow, 2 forced down-scroll
};

// ---- cave triggers 8367h, 20 x 7 (level-format.md 5.2, triggers.md 2) ---------------------

// Packed cell words: low byte = column, high byte = row (GetPlayerTile packing).
struct CaveTrigger {
    u16 source_tile = 0;  // +0: FFFFh = unused record
    u16 camera = 0;       // +2: camera target (col, row)
    u16 dest = 0;         // +4: destination cell (col, row); player X/Y = byte * 16
    u8 gate = 0;          // +6: stored into ScrollFollowGate
};
inline constexpr std::size_t kCaveTriggerCount = 20;
inline constexpr u16 kCaveTriggerUnused = 0xFFFF;

// ---- proximity triggers 83F3h, 15 x 0Ah (level-format.md 5.3, proximity-trap-residue.md) ----

struct ProximityTrigger {
    u16 map_offset = 0;   // +0: block reference cell row<<8|col; FFFFh = unused record
    u8 cols = 0;          // +2
    u8 rows = 0;          // +3
    u16 state = 0;        // +4: packed trigger cell; FFFFh idle, FFFEh fired
    u16 bank_cursor = 0;  // +6: pristine-bank byte offset; always FFFFh at run time (template quirk)
    u8 steps = 0;         // +8
};
inline constexpr std::size_t kProximityTriggerCount = 15;
inline constexpr u16 kProximityUnused = 0xFFFF;
inline constexpr u16 kProximityIdle = 0xFFFF;
inline constexpr u16 kProximityFired = 0xFFFE;

// ---- entity list 8489h, 2048-byte variable-stride arena (entities.md 3, enemies.md) -------
//
// Parsed in list order; the stride byte >= 32h that ends the list is not a record. Every kind
// has one stride in the shipped data; the loader rejects a record whose stride does not match
// its kind (EntityKindStride) or whose kind & 7Fh is above 12. Per-kind parameter bytes
// (+0Dh..) are typed per kind; every handler reads only its own kind's parameters (audited).
// Byte fields keep their raw pattern; handlers apply cbw where the original does.

struct KindGround {};      // 0  SpawnDropOverPlayer / UpdateGroundChild (tile box)
struct KindPassive {};     // 1  SpawnChildWhenVisible / CullChildOnly
struct KindBob {           // 2  SpawnFixedChild / UpdateBobChild
    i8 depth = 0;          // +0Dh: px below the spawner
    i8 speed = 0;          // +0Eh: px per frame (<< 4 as a speed)
};
struct KindWalker {        // 3  SpawnChildLatchState37 / UpdateWalkerChild
    u8 range = 0;          // +0Dh: tiles from the entity X
};
struct KindOrbit {         // 4  SpawnChildResetCounters / UpdateOrbitChild
    u8 radius = 0;         // +0Dh: rope length px (u8)
    u8 amplitude = 0;      // +0Eh: swing amplitude, angle units
    u8 angle = 0;          // +0Fh: state (spawner zeroes)
    u8 rate = 0;           // +10h: state (spawner zeroes)
};
struct KindPounce {        // 5  SpawnChildLatched / UpdatePounceChild
    u8 range_x = 0;        // +0Dh: tiles
    u8 range_y = 0;        // +0Eh: tiles
    u8 speed = 0;          // +0Fh: u8 << 4, zero-extended
};
struct KindWanderer {      // 6  SpawnChildLatched / UpdateWanderingChild
    u8 range = 0;          // +0Dh: tiles
    i8 vel_x = 0;          // +0Eh: 1/8 px per frame (state)
    i8 vel_y = 0;          // +0Fh: 1/8 px per frame (state)
    i8 replan = 0;         // +10h: re-plan countdown (state)
    i16 acc_x = 0;         // +11h: X position, 1/8 px (state)
    i16 acc_y = 0;         // +13h: Y position, 1/8 px (state)
};
struct KindLeaper {        // 7  SpawnChildLatched / UpdateLeaperChild
    u8 range_x = 0;        // +0Dh: tiles
    i8 speed = 0;          // +0Eh: px per frame (<< 4 as a speed), both axes
};
struct KindHopper {        // 8  SpawnChildLatched / UpdateHopChild
    u8 range_x = 0;        // +0Dh: tiles
    i8 jump_speed = 0;     // +0Eh: px per frame upward (-(px << 4) as a speed)
    i8 speed_x = 0;        // +0Fh: px per frame (<< 4 as a speed)
    u8 range_y = 0;        // +10h: tiles
};
struct KindPatrol {        // 9  SpawnChildWithFlags / UpdatePatrolChild
    i16 left_x = 0;        // +0Dh: pixels
    i16 right_x = 0;       // +0Fh: pixels
    i8 speed = 0;          // +11h: current speed (spawner zeroes on every call)
    u8 max_speed = 0;      // +12h: u8, compared zero-extended
};
struct KindCharger {       // 10 SpawnChildOnPlayerBox / UpdateChargerChild (tile box)
    u8 speed = 0;          // +0Dh: u8, zero-extended, unshifted (1/16 px)
};
struct KindAmbush {        // 11 SpawnChildRandomY / UpdateLeapChild
    i8 speed_x = 0;        // +0Dh: px per frame (<< 4 as a speed)
    i8 jump_speed = 0;     // +0Eh: px per frame upward (-(px << 4) as a speed)
    i8 fall_cap = 0;       // +0Fh: px per frame (<< 4 as a speed)
};
struct KindRoller {        // 12 SpawnChildOnApproach / UpdateLaunchedChild
    i8 speed = 0;          // +0Dh: px per frame (<< 4 as a speed)
};

// Alternative index = kind & 7Fh.
using EntityParams = std::variant<KindGround, KindPassive, KindBob, KindWalker, KindOrbit, KindPounce,
                                  KindWanderer, KindLeaper, KindHopper, KindPatrol, KindCharger,
                                  KindAmbush, KindRoller>;

inline constexpr std::size_t kEntityKindCount = 13;
// Stride per kind in the shipped data (entities.md 3).
inline constexpr std::array<u8, kEntityKindCount> kEntityKindStride = {
    0x0D, 0x0D, 0x0F, 0x0E, 0x11, 0x10, 0x15, 0x0F, 0x11, 0x13, 0x0E, 0x10, 0x0F};

inline constexpr u8 kEntityKindMask = 0x7F;
inline constexpr u8 kEntityExpertOnly = 0x80;   // kind bit 7: skipped unless ExpertMode == 1
inline constexpr u16 kEntityRetired = 0xFFFF;   // sprite word
inline constexpr u8 kEntityEndStride = 0x32;    // UpdateObjects: stride >= 32h ends the list

// ENTF_* (entity +4)
inline constexpr u8 kEntFall = 0x01;
inline constexpr u8 kEntKeep = 0x02;
inline constexpr u8 kEntBusy = 0x04;
inline constexpr u8 kEntTerrain = 0x08;
inline constexpr u8 kEntNoHit = 0x10;
inline constexpr u8 kEntNoBounce = 0x20;
inline constexpr u8 kEntClimber = 0x40;
inline constexpr u8 kEntClimbing = 0x80;

struct Entity {
    u8 stride = 0;         // +0
    u8 kind = 0;           // +1: kind | 80h expert only (raw; handlers mask)
    u16 sprite = 0;        // +2: child frame and script key; FFFFh = retired
    u8 flags = 0;          // +4: ENTF_*
    u8 hp = 0;             // +5: copied to child hit points
    u8 period = 0;         // +6: units of 4 frames
    u8 timer = 0;          // +7: saturating counter; kind 10 charge countdown, kind 12 off-screen count
    i8 score_class = 0;    // +8: kill popup frame = score_class + 4Ah
    i16 x = 0;             // +9: X pixels; kinds 0, 10: tile box bytes (box_col, box_row)
    i16 y = 0;             // +0Bh: Y pixels; kinds 0, 10: tile box bytes (box_cols, box_rows)
    EntityParams params{}; // +0Dh..: alternative = kind & 7Fh

    // Tile box of kinds 0 and 10: bytes +9 x, +0Ah y, +0Bh w, +0Ch h.
    constexpr u8 box_col() const { return lo8(as_unsigned(x)); }
    constexpr u8 box_row() const { return hi8(as_unsigned(x)); }
    constexpr u8 box_cols() const { return lo8(as_unsigned(y)); }
    constexpr u8 box_rows() const { return hi8(as_unsigned(y)); }
};

inline constexpr std::size_t kEntityArenaBytes = 2048;
inline constexpr std::size_t kEntityCapacity = kEntityArenaBytes / 0x0D;  // 157 shortest records

struct EntityList {
    std::array<Entity, kEntityCapacity> records{};
    u16 count = 0;   // records before the end stride
};

// ---- sprite banks 8C89h (level-format.md 5.7) ----------------------------------------------

struct SpriteBanks {
    u16 sprite_bank_a = 0x0035;  // SpriteBankA 8C89 (image 0035h)
    u16 sprite_bank_b = 0x0138;  // SpriteBankB 8C8B (image 0138h)
};

// ---- cell-change (secret tile) records 8C8Dh, 80 x 5 (level-format.md 5.5, triggers.md 4) ---

struct CellChange {
    u8 camouflage_tile = 0;  // +0
    u8 saved_tile = 0;       // +1
    u8 timer_flags = 0;      // +2: 80h armed countdown, 40h burst class, low bits countdown
    u16 cell = 0;            // +3: row<<8|col; FFFFh = unused or consumed
};
inline constexpr std::size_t kCellChangeCount = 80;
inline constexpr u16 kCellConsumed = 0xFFFF;

// ---- effect sources 8F1Dh, 70 x 7 (level-format.md 5.6, items-and-scoring.md) --------------

struct EffectSource {
    i16 x = 0;      // +0
    i16 y = 0;      // +2: sway is added in place by BuildEffectDrawList
    u16 frame = 0;  // +4: FFFFh = unused/consumed; 2000h/4000h/8000h as a slot frame word
    i8 sway = 0;    // +6: phase -3..3
};
inline constexpr std::size_t kEffectSourceCount = 70;
inline constexpr u16 kEffectSourceUnused = 0xFFFF;

// ---- terrain entities 9107h, 16 x 0Fh (level-format.md 5.8, entities.md 11) ----------------
//
// The motion kind is fixed by flags low nibble (8 = falling) and never changes at run time
// (only bit 40h is written); bytes +7..+0Eh are typed per kind.

struct TerrainFalling {
    u8 fall_speed = 0;     // +7: 1/16 px
    u8 reload = 0;         // +9: ride-delay reload
    u8 state = 0;          // +0Ah: 0 rest/rise, 1 fall, 2 landed
    i16 displacement = 0;  // +0Bh: pixels below the rest Y
    u8 delay = 0;          // +0Dh: ride/landed countdown
};
struct TerrainDirectional {
    u16 target = 0;        // +7: low byte = signed target speed; the reversal negates the word +7..+8
    u16 period = 0;        // +0Ah: cruise period
    u16 counter = 0;       // +0Ch: cruise counter
    i8 cur_speed = 0;      // +0Eh: current speed

    constexpr u8 target_speed() const { return lo8(target); }
    constexpr void set_target_speed(u8 v) { target = with_lo8(target, v); }
};
using TerrainMotion = std::variant<TerrainFalling, TerrainDirectional>;

struct TerrainEntity {
    i16 x = 0;            // +0
    i16 y = 0;            // +2: rest Y for the falling kind (displacement added around the update)
    u16 sprite = 0;       // +4: frame; FFFFh = free
    u8 flags = 0;         // +6: low nibble 8 falling, else direction = flags & 7; 40h ridden; 80h always
    TerrainMotion motion{};

    constexpr bool falling() const { return (flags & 0x0F) == 8; }
};
inline constexpr std::size_t kTerrainEntityCount = 16;
inline constexpr u16 kTerrainFree = 0xFFFF;
inline constexpr u8 kTerrainRidden = 0x40;
inline constexpr u8 kTerrainAlways = 0x80;

// ---- boss block 91F7h..9202h (level-format.md 5.9, bosses.md 2.1) --------------------------

struct BossBlock {
    i16 boss_min_x = 0;     // BossMinX 91F7
    i16 boss_max_x = 0;     // BossMaxX 91F9
    u8 boss_level_factor = 0;  // BossLevelFactor 91FB
    i16 boss_energy = 0;    // BossEnergy 91FC: defeat when negative
    u8 boss_state = 0;      // BossState 91FE: FFh inactive, 0..7
    i16 boss_x = 0;         // BossX 91FF
    i16 boss_y = 0;         // BossY 9201
};
inline constexpr u8 kBossInactive = 0xFF;

// ---- the reset-template block 815Eh..9202h (10A5h bytes) -----------------------------------

struct LevelBlock {
    LevelHeader header{};                                        // 815E..8166
    std::array<u16, kTileIdCount> tile_foreground_graphic{};     // TileForegroundGraphic 8167: FRONT.SQZ graphic
    std::array<CaveTrigger, kCaveTriggerCount> cave_triggers{};  // 8367
    std::array<ProximityTrigger, kProximityTriggerCount> proximity_triggers{};  // 83F3
    EntityList entities{};                                       // 8489
    SpriteBanks sprite_banks{};                                  // 8C89
    std::array<CellChange, kCellChangeCount> cell_changes{};     // 8C8D
    std::array<u8, kTileIdCount> tile_solid_props{};             // TileSolidProps 8E1D: s8 per tile (cbw at use)
    std::array<EffectSource, kEffectSourceCount> effect_sources{};  // 8F1D
    std::array<TerrainEntity, kTerrainEntityCount> terrain_entities{};  // 9107
    BossBlock boss{};                                            // 91F7
};

// The whole state block as LoadLevel copies it (7E5Eh..9202h).
struct LevelStateBlock {
    LevelTileTables tables{};
    LevelBlock block{};
};

}  // namespace pre2::assets
