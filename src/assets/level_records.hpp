// The state block of a decoded LEVELn.SQZ (5029 bytes, which LoadLevel copies into the original's
// data; docs/STATE_MAP.md gives the addresses) as typed records. level-format.md section 5; record
// layouts include/RECORDS.INC; per-kind entity parameters entities.md section 3, enemies.md,
// entity-kinds.json.
//
// The asset loader fills a LevelStateBlock. GameState keeps the three tile tables and a template
// copy of the LevelBlock (LoadLevel step 9) per level, and a live LevelBlock that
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

// ---- tile tables (class L: loaded, never restored from the template) -------------------------

struct LevelTileTables {
    std::array<u8, kTileIdCount> side_tile_class_table{};  // SideTileClassTable: 0, 1, 2 (SideTileHandlers)
    std::array<u8, kTileIdCount> ground_type_table{};      // GroundTypeTable: 0..6 (GroundTileHandlers)
    std::array<u8, kTileIdCount> tile_flags_table{};       // TileFlagsTable: 0Fh ceiling, 10h, 20h, 40h, 80h
};

// TileFlagsTable bits (level-format.md 4.1).
inline constexpr u8 kTileFlagCeilingMask = 0x0F;   // the ceiling handler's index
// The runtime models the adjacent ground and ceiling dispatches reached by higher side classes.
inline constexpr unsigned kSideContactCount = 13;
inline constexpr unsigned kGroundContactCount = 10;
inline constexpr unsigned kCeilingContactCount = 3;
inline constexpr u8 kTileFlagWallImpact = 0x10;    // an open tile beside the player with it releases a fly (SideTileWallImpactHandler)
inline constexpr u8 kTileFlagDip = 0x20;           // a bridge tile: it sags under the player (the next id)
inline constexpr u8 kTileFlagForeground = 0x40;    // redrawn over the sprites (TileForegroundGraphic)
inline constexpr u8 kTileFlagAnimStart = 0x80;     // the first tile of an animated triple

// ---- header (level-format.md 5.1) -----------------------------------------------------------

// LevelFlags: how the camera follows and how hard landings end. The shipped levels hold 00h or
// 01h, and 06h on the tower (level 5, until the hero reaches the tree) and the minotaur's level
// (9). Bits 3..7 are never set.
struct LevelFlags {
    u8 bits = 0;

    // Bit 0: the camera keeps a standing hero closer to the middle row (its narrow dead zone,
    // camera.md 3.3), and a hard landing does not bounce (LandPlayerOnGround).
    static constexpr u8 kCloseFollow = 0x01;
    // Bit 1: no horizontal follow: the camera's column moves neither with the hero nor for the
    // look-around or the level entry's pan.
    static constexpr u8 kNoHorizontalFollow = 0x02;
    // Bit 2: the view sinks a pixel a frame, and a hero above it is lost (a descent).
    static constexpr u8 kSinkingView = 0x04;

    constexpr bool close_vertical_follow() const { return (bits & kCloseFollow) != 0; }
    constexpr bool hard_landings_bounce() const { return (bits & kCloseFollow) == 0; }
    constexpr bool follows_horizontally() const { return (bits & kNoHorizontalFollow) == 0; }
    constexpr bool view_sinks() const { return (bits & kSinkingView) != 0; }
    // No bit but bit 0 set: the tower's descent is over (the tree's fight runs only then; the
    // original tests LevelFlags & FEh).
    constexpr bool descent_over() const { return (bits & ~kCloseFollow & 0xFF) == 0; }
    // The tree's cave clears every bit but bit 0 (LevelFlags &= 1).
    constexpr void end_descent() { bits &= kCloseFollow; }

    friend constexpr bool operator==(LevelFlags, LevelFlags) = default;
};

struct LevelHeader {
    u16 camera_band_top_row = 0;    // CameraBandTopRow: map row
    i16 level_start_x = 0;          // LevelStartX: pixels
    i16 level_start_y = 0;          // LevelStartY: pixels, bottom anchor
    u16 camera_right_limit_col = 0; // CameraRightLimitCol: tile column (TryCaveTrigger writes EC)
    LevelFlags level_flags{};       // LevelFlags
};

// ---- cave triggers, 20 x 7 (level-format.md 5.2, triggers.md 2) ---------------------------

// Packed cell words: low byte = column, high byte = row (GetPlayerTile packing).
struct CaveTrigger {
    u16 source_tile = 0;  // +0: 0xFFFF = unused record
    u16 camera = 0;       // +2: camera target (col, row)
    u16 dest = 0;         // +4: destination cell (col, row); player X/Y = byte * 16
    u8 gate = 0;          // +6: stored into ScrollFollowGate
};
inline constexpr std::size_t kCaveTriggerCount = 20;
inline constexpr u16 kCaveTriggerUnused = 0xFFFF;

// ---- proximity triggers, 15 x 0Ah (level-format.md 5.3, proximity-trap-residue.md) ----------

struct ProximityTrigger {
    u16 map_offset = 0;   // +0: block reference cell row<<8|col; 0xFFFF = unused record
    u8 cols = 0;          // +2
    u8 rows = 0;          // +3
    u16 state = 0;        // +4: packed trigger cell; 0xFFFF idle, 0xFFFE fired
    u16 bank_cursor = 0;  // +6: original fill offset; reset restores it, each rise steps it back
    u8 steps = 0;         // +8

    static constexpr unsigned kSavedCellCount = 256;
    constexpr u8 saved_rows() const { return static_cast<u8>(rows + steps); }
};
inline constexpr std::size_t kProximityTriggerCount = 15;
inline constexpr u16 kProximityUnused = 0xFFFF;
inline constexpr u16 kProximityIdle = 0xFFFF;
inline constexpr u16 kProximityFired = 0xFFFE;

// ---- the spawners (the entity list), 2048-byte variable-stride arena (entities.md 3, enemies.md)
//
// Parsed in list order; the stride byte >= 32h that ends the list is not a record. Every kind
// has one stride in the shipped data. The loader rejects a record shorter than its kind
// requires or a kind above 12. Per-kind parameter bytes
// (+0Dh..) are typed per kind; every handler reads only its own kind's parameters (audited).
// Byte fields keep their raw pattern; handlers apply cbw where the original does.

struct KindDropper {};      // 0  SpawnDropOverPlayer / UpdateGroundChild (tile box)
struct KindPassive {};     // 1  SpawnChildWhenVisible / CullChildOnly
struct KindRopeBob {           // 2  SpawnFixedChild / UpdateBobChild
    i8 depth = 0;          // +0Dh: px below the spawner
    i8 speed = 0;          // +0Eh: px per frame (<< 4 as a speed)
};
struct KindRopeWalker {        // 3  SpawnChildLatchState37 / UpdateWalkerChild
    u8 range = 0;          // +0Dh: tiles from the spawner X
};
struct KindPendulum {         // 4  SpawnChildResetCounters / UpdateOrbitChild
    u8 radius = 0;         // +0Dh: rope length px (u8)
    u8 amplitude = 0;      // +0Eh: swing amplitude, angle units
    u8 angle = 0;          // +0Fh: state (spawner zeroes)
    u8 rate = 0;           // +10h: state (spawner zeroes)
};
struct KindPouncer {        // 5  SpawnChildLatched / UpdatePounceChild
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
struct KindDiver {        // 7  SpawnChildLatched / UpdateLeaperChild
    u8 range_x = 0;        // +0Dh: tiles
    i8 speed = 0;          // +0Eh: px per frame (<< 4 as a speed), both axes
};
struct KindHopper {        // 8  SpawnChildLatched / UpdateHopChild
    u8 range_x = 0;        // +0Dh: tiles
    i8 jump_speed = 0;     // +0Eh: px per frame upward (-(px << 4) as a speed)
    i8 speed_x = 0;        // +0Fh: px per frame (<< 4 as a speed)
    u8 range_y = 0;        // +10h: tiles
};
struct KindPatroller {        // 9  SpawnChildWithFlags / UpdatePatrolChild
    i16 left_x = 0;        // +0Dh: pixels
    i16 right_x = 0;       // +0Fh: pixels
    i8 speed = 0;          // +11h: current speed (spawner zeroes on every call)
    u8 max_speed = 0;      // +12h: u8, compared zero-extended
};
struct KindCharger {       // 10 SpawnChildOnPlayerBox / UpdateChargerChild (tile box)
    u8 speed = 0;          // +0Dh: u8, zero-extended, unshifted (1/16 px)
};
struct KindAmbusher {        // 11 SpawnChildRandomY / UpdateLeapChild
    i8 speed_x = 0;        // +0Dh: px per frame (<< 4 as a speed)
    i8 jump_speed = 0;     // +0Eh: px per frame upward (-(px << 4) as a speed)
    i8 fall_cap = 0;       // +0Fh: px per frame (<< 4 as a speed)
};
struct KindRoller {        // 12 SpawnChildOnApproach / UpdateLaunchedChild
    i8 speed = 0;          // +0Dh: px per frame (<< 4 as a speed)
};

// Alternative index = kind & 7Fh.
using SpawnerParams = std::variant<KindDropper, KindPassive, KindRopeBob, KindRopeWalker, KindPendulum, KindPouncer,
                                  KindWanderer, KindDiver, KindHopper, KindPatroller, KindCharger,
                                  KindAmbusher, KindRoller>;

inline constexpr std::size_t kSpawnerKindCount = std::variant_size_v<SpawnerParams>;
// Stride per kind in the shipped data (entities.md 3).
inline constexpr std::array<u8, kSpawnerKindCount> kSpawnerKindStride = {
    0x0D, 0x0D, 0x0F, 0x0E, 0x11, 0x10, 0x15, 0x0F, 0x11, 0x13, 0x0E, 0x10, 0x0F};

inline constexpr u8 kSpawnerKindMask = 0x7F;
inline constexpr u8 kSpawnerExpertOnly = 0x80;   // kind bit 7: skipped unless ExpertMode == 1
inline constexpr u16 kSpawnerRetired = 0xFFFF;   // sprite word: the spawner places no more creatures
inline constexpr u8 kSpawnerEndStride = 0x32;    // UpdateObjects: stride >= 32h ends the list

// The spawner flags (+4; the reconstruction's ENTF_*)
inline constexpr u8 kSpawnerFall = 0x01;
inline constexpr u8 kSpawnerKeep = 0x02;
inline constexpr u8 kSpawnerBusy = 0x04;
inline constexpr u8 kSpawnerTerrain = 0x08;
inline constexpr u8 kSpawnerNoHit = 0x10;
inline constexpr u8 kSpawnerNoBounce = 0x20;
inline constexpr u8 kSpawnerClimber = 0x40;
inline constexpr u8 kSpawnerClimbing = 0x80;

struct Spawner {
    u8 stride = 0;         // record size for the reference image, including extra bytes in the file
    bool expert_only = false;
    u16 sprite = 0;        // +2: the creature's frame and script key; 0xFFFF = retired
    u8 flags = 0;          // +4: ENTF_*
    u8 hp = 0;             // +5: copied to the creature's hit points
    u8 period = 0;         // +6: units of 4 frames
    u8 timer = 0;          // +7: saturating counter; kind 10 charge countdown, kind 12 off-screen count
    i8 score_class = 0;    // +8: kill popup frame = score_class + 4Ah
    i16 x = 0;             // +9: X pixels; kinds 0, 10: tile box bytes (box_col, box_row)
    i16 y = 0;             // +0Bh: Y pixels; kinds 0, 10: tile box bytes (box_cols, box_rows)
    SpawnerParams params{};  // +0Dh..: alternative = kind & 7Fh

    constexpr unsigned kind() const { return static_cast<unsigned>(params.index()); }
    constexpr u8 raw_kind() const { return static_cast<u8>(kind() | (expert_only ? kSpawnerExpertOnly : 0)); }
    constexpr bool is_retired() const { return sprite == kSpawnerRetired; }

    // Tile box of kinds 0 and 10: bytes +9 x, +0Ah y, +0Bh w, +0Ch h.
    constexpr u8 box_col() const { return lo8(as_unsigned(x)); }
    constexpr u8 box_row() const { return hi8(as_unsigned(x)); }
    constexpr u8 box_cols() const { return lo8(as_unsigned(y)); }
    constexpr u8 box_rows() const { return hi8(as_unsigned(y)); }
};

inline constexpr std::size_t kSpawnerArenaBytes = 2048;
inline constexpr std::size_t kSpawnerCapacity = kSpawnerArenaBytes / 0x0D;  // 157 shortest records

struct SpawnerList {
    std::array<Spawner, kSpawnerCapacity> records{};
    u16 count = 0;   // records before the end stride
};

// ---- sprite banks (level-format.md 5.7) ----------------------------------------------------

// SpriteBankA of a level whose spawners keep their sprite numbers (RebaseEntitySpriteRefs).
inline constexpr u16 kNoSpriteBank = 0xFFFF;
inline constexpr u16 kLevelSpriteBankA = 0x0035;
inline constexpr u16 kLevelSpriteBankB = 0x0138;
inline constexpr u16 kSpriteFrameIndexMask = 0x1FFF;

struct SpriteBanks {
    u16 sprite_bank_a = kLevelSpriteBankA;
    u16 sprite_bank_b = kLevelSpriteBankB;

    // Pickups and platforms use one bank delta even when their frames are in bank B.
    constexpr u16 pickup_or_platform_frame(u16 word) const {
        return static_cast<u16>(word - sprite_bank_a + kLevelSpriteBankA);
    }
};

// ---- cell-change (secret tile) records, 80 x 5 (level-format.md 5.5, triggers.md 4) ---------

inline constexpr std::size_t kCellChangeCount = 80;
inline constexpr u16 kCellConsumed = 0xFFFF;   // the cell word of an unused or used-up record

struct CellChange {
    u8 camouflage_tile = 0;  // +0
    u8 saved_tile = 0;       // +1
    u8 timer_flags = 0;      // +2: 80h armed countdown, 40h burst class, low bits countdown
    u16 cell = 0;            // +3: row<<8|col; kCellConsumed

    constexpr bool is_consumed() const { return cell == kCellConsumed; }
};

// ---- effect sources, 70 x 7 (level-format.md 5.6, items-and-scoring.md) --------------------

inline constexpr std::size_t kPickupCount = 70;
inline constexpr u16 kPickupUnused = 0xFFFF;   // the frame word of an unused or collected pickup

struct Pickup {
    i16 x = 0;      // +0
    i16 y = 0;      // +2: sway is added in place by BuildEffectDrawList
    u16 frame = 0;  // +4: a render slot's frame word (game/records.hpp), or kPickupUnused
    i8 sway = 0;    // +6: phase -3..3

    constexpr bool is_unused() const { return frame == kPickupUnused; }
};

// ---- the platforms (terrain entities), 16 x 0Fh (level-format.md 5.8, entities.md 11) -------
//
// The motion kind is fixed by flags low nibble (8 = falling) and never changes at run time
// (only bit 40h is written); bytes +7..+0Eh are typed per kind.

struct FallingPlatform {
    u8 fall_speed = 0;     // +7: 1/16 px
    u8 reload = 0;         // +9: ride-delay reload
    u8 state = 0;          // +0Ah: 0 rest/rise, 1 fall, 2 landed
    i16 displacement = 0;  // +0Bh: pixels below the rest Y
    u8 delay = 0;          // +0Dh: ride/landed countdown
};
struct MovingPlatform {
    u16 target = 0;        // +7: low byte = signed target speed; the reversal negates the word +7..+8
    u16 period = 0;        // +0Ah: cruise period
    u16 counter = 0;       // +0Ch: cruise counter
    i8 cur_speed = 0;      // +0Eh: current speed

    constexpr u8 target_speed() const { return lo8(target); }
    constexpr void set_target_speed(u8 v) { target = with_lo8(target, v); }
};
using PlatformMotion = std::variant<FallingPlatform, MovingPlatform>;

inline constexpr std::size_t kPlatformCount = 16;
inline constexpr u16 kPlatformFree = 0xFFFF;   // the sprite word of an unused platform record
inline constexpr u8 kPlatformMotionMask = 0x0F;
inline constexpr u8 kPlatformFalling = 8;

struct Platform {
    i16 x = 0;            // +0
    i16 y = 0;            // +2: rest Y for the falling kind (displacement added around the update)
    u16 sprite = 0;       // +4: frame; kPlatformFree
    u8 flags = 0;         // +6: low nibble 8 falling, else direction = flags & 7; 40h ridden; 80h always
    PlatformMotion motion{};

    constexpr bool falling() const { return std::holds_alternative<FallingPlatform>(motion); }
    constexpr bool is_free() const { return sprite == kPlatformFree; }
};
inline constexpr u8 kPlatformRidden = 0x40;
inline constexpr u8 kPlatformAlways = 0x80;

// ---- boss block (level-format.md 5.9, bosses.md 2.1) ----------------------------------------

struct BossBlock {
    i16 boss_min_x = 0;     // BossMinX
    i16 boss_max_x = 0;     // BossMaxX
    u8 boss_level_factor = 0;  // BossLevelFactor
    i16 boss_energy = 0;    // BossEnergy: defeat when negative
    u8 boss_state = 0;      // BossState: FFh inactive, 0..7
    i16 boss_x = 0;         // BossX
    i16 boss_y = 0;         // BossY
};
inline constexpr u8 kBossInactive = 0xFF;

// ---- the reset-template block (4261 bytes) --------------------------------------------------

struct LevelBlock {
    LevelHeader header{};
    std::array<u16, kTileIdCount> tile_foreground_graphic{};     // TileForegroundGraphic: FRONT.SQZ graphic
    std::array<CaveTrigger, kCaveTriggerCount> cave_triggers{};
    std::array<ProximityTrigger, kProximityTriggerCount> proximity_triggers{};
    SpawnerList spawners{};
    SpriteBanks sprite_banks{};
    std::array<CellChange, kCellChangeCount> cell_changes{};
    std::array<u8, kTileIdCount> tile_solid_props{};             // TileSolidProps: s8 per tile (sign-extended at use)
    std::array<Pickup, kPickupCount> pickups{};
    std::array<Platform, kPlatformCount> platforms{};
    BossBlock boss{};
};

// The whole state block as LoadLevel copies it.
struct LevelStateBlock {
    LevelTileTables tables{};
    LevelBlock block{};
};

}  // namespace pre2::assets
