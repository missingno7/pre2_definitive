// GameState: every value the simulation reads or writes, grouped by lifetime class
// (game-state.md 1): S session, G game, L level, F life (ResetLevelState), T tick scratch,
// L* / F* / L5 sequence state, X screen-only. docs/STATE_MAP.md maps every DATA label to a field.
//
// Defaults are the image values of the original DATA/CODE bytes. The reset helpers at the end
// are pure data operations with the exact coverage of game-state.md 2.
#pragma once

#include <array>
#include <cstddef>

#include "assets/level_records.hpp"
#include "assets/types.hpp"
#include "core/int.hpp"
#include "game/controls.hpp"
#include "game/flow_state.hpp"
#include "game/original_layout.hpp"
#include "game/present_state.hpp"
#include "game/records.hpp"
#include "game/screen_state.hpp"
#include "game/tables/boss.hpp"
#include "game/tables/level.hpp"
#include "game/tables/player.hpp"
#include "game/tables/refs.hpp"
#include "game/view.hpp"

namespace pre2 {

// ---- S: session (never reset by gameplay) ---------------------------------------------------

struct Clocks {                       // timing.md; S
    u16 timer_tick_count = 0;         // TimerTickCount: INT 8 ticks, +1 per tick
    u8 slow_tick_divider = 0;         // SlowTickDivider
    u16 last_frame_tick = 0;          // LastFrameTick: TimerTickCount at the last frame present
    u16 slow_tick_count = 0;          // SlowTickCount
    u16 slow_tick_count_high = 0;     // SlowTickCountHigh
};

struct Rng {                          // random.md
    u16 random_seed = 0x1234;         // RandomSeed (S, never reset)
    u8 wind_rand_a = 0x05;            // WindRandA..C, WindRandWord (L*: LevelStart tail re-seeds)
    u8 wind_rand_b = 0x22;
    u8 wind_rand_c = 0x86;
    u16 wind_rand_word = 0xE58D;
};

// BridgeDipTile when no bridge cell is dipped (the image value).
inline constexpr u16 kNoBridgeDip = 0x55AA;

struct SessionState {                 // S, never reset (game-state.md 4.3)
    // BridgeDipTile: the map cell of the dipped bridge tile. quirk: never reset, not even by a
    // level load (game-state.md 4.3). A bridge the hero stands on as a level ends stays recorded,
    // and his first ground contact in the next level steps that cell back in the new map: while
    // the tile id below the new map's tile there carries the dip flag, the cell is rewritten
    // (update_bridge_dip, player_collision.cpp).
    u16 bridge_dip_cell = kNoBridgeDip;
    AnimPhaseRef tile_anim_phase{};   // AnimRemapPtr: the animated tiles' phase table 0..2 (image: 0)
    // AltMomentumStep: the hang glider's tilt 0..6, 3 = level. quirk: never reset (game-state.md
    // 4.3): the next glider, in this life, the next or the next level, starts at the tilt the last
    // flight left (player.cpp control_glider_flight, update_glider_pose).
    u8 glider_pitch = 0x03;
    u16 last_effect_tick = 0;         // LastEffectTick: SpritePassCounter of the last cell-change effect
    VScrollStepRef vscroll_step_table{};  // VScrollDirtyStepPtr: the step table with overlay tiles in view (image coarse; kFine when CpuClass >= 3)
    // The word a null record pointer addresses (original_layout.hpp): the unset animation
    // cursor's frame word and the ceiling-push record's X, which CeilingTileHeadBump can move.
    u16 null_record_x = kNullRecordImageX;
};

// ---- T: input (KeyboardIsr / PollInputState; input.md 2-5) ----------------------------------

// Where the last poll took the six game inputs from. All six come from one source per poll.
enum class InputSource : u8 {
    Keyboard,         // the key table (a held input is its FFh)
    DemoLog,          // the input log of a demo (a held input is 01h)
};

struct InputState {
    std::array<u8, 128> key_down_table{};  // KeyDownTable: per scan code FFh = held, 00h = up (KeyDown* entries)
    u8 last_scan_code = 0;            // LastScanCode: last byte from the keyboard
    bool input_fire = false;          // InputFire..InputLeft: the six game inputs, held
    bool input_look = false;
    bool input_up = false;
    bool input_down = false;
    bool input_right = false;
    bool input_left = false;
    InputSource source = InputSource::Keyboard;

    // A held input as the original stores it: the source's byte. Every game rule reads only
    // whether an input is held; the byte shows only in the trace and in the per-life copies of
    // the last poll (PlayerLife::horizontal_input_held, TraceOnlyLife::vertical_input_held).
    constexpr u8 held_byte(bool held) const {
        if (!held) return 0x00;
        return source == InputSource::Keyboard ? u8{0xFF} : u8{0x01};
    }
};

// ---- G*: the input log (seeded from KEYB.SQZ; input.md 6) ------------------------------------

struct InputLog {
    std::array<InputLogEntry, kInputLogEntries> entries{};  // InputLog/InputLogCounts; [1022] = end word
    u8 demo_expert_flag = 0;          // DemoExpertFlag
    u8 demo_start_level = 0;          // DemoStartLevel
    u16 input_log_cursor = 0;         // InputLogCursor: byte offset (entry * 2), records below 7FCh
    u8 demo_playback = 0;             // DemoPlayback (G)
    u8 demo_input_value = 0;          // DemoInputValue (G)
    u8 demo_repeat_count = 0;         // DemoRepeatCount (G)
};

// ---- G: game progress (new game / game over; game-state.md 4.1) ------------------------------

inline constexpr std::size_t kItemTallyCount = 0x71;

struct GameProgress {
    u8 lives = 0;                     // Lives (new game 2)
    u16 extra_life_blocks = 0;        // ExtraLifeBlocks
    u32 score = 0;                    // ScoreHigh:ScoreLow (two words in the original)
    std::array<u8, kItemTallyCount> item_tally_counts{};  // ItemTallyCounts (per level; ResetItemTally)
    u16 item_total = 0;               // ItemTotal
    u8 bonus_letter_mask = 0;         // BonusLetterMask
    u8 special_item_mask = 0;         // SpecialItemMask
    u8 player_weapon_type = 0x03;     // PlayerWeaponType (image 3; new game 0)
    u8 player_attack_power = 0;       // PlayerAttackPower (new game 14h)
    u8 current_level = 0;             // CurrentLevel
    u8 expert_mode = 0;               // ExpertMode

    // The score wraps at 2^32 like the original's add/adc on its two words.
    constexpr void add_score(u16 points) { score += points; }
};

// ---- L: level (LoadLevel / LevelStart; never restored by a respawn) ----------------------------

// The map is 256 columns wide: a cell index is row << 8 | column, one row down is +kMapRow, and
// the index wraps at the map's ends (64K cells).
inline constexpr std::size_t kMapBytes = 0x10000;
inline constexpr u16 kMapRow = 0x100;

// Speeds are in 1/16 pixel per frame. The whole pixels a speed moves in one frame round toward
// minus infinity: +1..+15 move 0 px, -1..-15 move one pixel left (physics-and-collision.md 1).
constexpr i16 pixel_step(i16 speed) { return static_cast<i16>(speed >> 4); }

// The tile (16 pixels) a position in pixels lies in; the position is read as signed, so a point
// left of or above the map has a negative tile.
constexpr i16 tile_of(i16 pixel) { return static_cast<i16>(pixel >> 4); }

// The map cell of a pixel position. Row and column are taken modulo 256, as the original
// assembles the cell from two bytes: a point left of or above the map wraps into its other edge.
constexpr u16 cell_at(i16 x, i16 y) { return static_cast<u16>((tile_of(y) & 0xFF) << 8 | (tile_of(x) & 0xFF)); }

// The cells above and below `cell`; from row 0 up wraps to row 255 and back.
constexpr u16 cell_above(u16 cell) { return static_cast<u16>(cell - kMapRow); }
constexpr u16 cell_below(u16 cell) { return static_cast<u16>(cell + kMapRow); }

// A tile's surface property (TileSolidProps; physics-and-collision.md 7): bits 0..3 the surface's
// depth below the cell top in pixels; bit 4: it descends to the right by (X within the tile) / 3,
// else bit 5: it ascends. With neither bit the whole property is a fixed depth.
inline constexpr u8 kSlopeDescends = 0x10;
inline constexpr u8 kSlopeAscends = 0x20;
inline constexpr u8 kSlopeDepthMask = 0x0F;

// The surface's depth under a point at pixel X `x` (Original: SlopeHeightOffset for the player,
// ComputeBobOffset for a creature). The caller widens the property byte to 16 bits, signed or
// not as the original reads it: a fixed depth is that value; a slope (0..15 plus or minus 0..5)
// may lie above the cell top.
constexpr i16 surface_depth(i16 property, i16 x) {
    if ((property & (kSlopeDescends | kSlopeAscends)) == 0) return property;
    const int along = (x & 0x0F) / 3;   // 0..5 across the tile
    const int depth = property & kSlopeDepthMask;
    return static_cast<i16>((property & kSlopeDescends) != 0 ? depth + along : depth - along);
}
inline constexpr std::size_t kAnimPhaseCount = AnimPhaseRef::kPhaseCount;

struct LevelState {
    u8 loaded_level = 0xFF;                           // level id whose files LoadLevel used (FFh: none);
                                                      // CurrentLevel moves ahead of it at an exit
    assets::LevelTileTables tables{};                 // the level's tile tables
    assets::LevelBlock block_template{};              // LevelTemplate: restore source
    std::array<u8, kMapBytes> map{};                  // the level map (LevelSegment); rows >= map_rows read stale/0
    u8 map_rows = 0;                                  // MapRows
    std::array<u8, assets::kTileIdCount> tile_class_table{};  // TileClassTable: ClassifyTileCache
    std::array<std::array<u8, assets::kTileIdCount>, kAnimPhaseCount> anim_phase_tables{};  // AnimPhase0..2Table
    std::array<u8, assets::kTileIdCount> anim_tile_flags{};   // AnimTileFlags (AnimTileFlagsTail = [1..])
    std::array<PristineBlock, kPristineBlockCount> pristine_bank{};  // SavePristineTriggerRows
    u8 pristine_block_count = 0;
    u16 secret_cell_total = 0;                        // SecretCellTotal..LevelItemsCollected (collect totals)
    u16 secret_cells_revealed = 0;
    u16 level_item_total = 0;
    u16 level_items_collected = 0;
    i16 checkpoint_x = 0;                             // CheckpointX/Y: the player's position there
    i16 checkpoint_y = 0;
    u8 player_box_spawn_index = 0;                    // PlayerBoxSpawnIndex: entry 0..7 of PlayerBoxSpawnOffsets

    // The tile of map cell `cell` (any of the 64K: past MapRows the segment's other contents).
    u8 tile_at(u16 cell) const { return map[cell]; }
};

// ---- F: the per-life state (ResetLevelState; game-state.md 4.2) ---------------------------------
//
// The original keeps these values in one block of its data that ResetLevelState clears at every
// level start and respawn (the gorilla's part of it is BossWorkspace::fight). Here they are grouped
// by what they belong to; reset_life_block resets every group at that one moment. Unlabelled,
// unread bytes of the block are not kept.

// AirborneFlag: what the hero's feet found in the last collision pass (UpdatePlayerCollision
// clears it, the tile handlers then set it).
enum class GroundContact : u8 {
    None = 0,         // no landing and no fall: the hard-landing bounce, a deadly tile, a ceiling
    InAir = 0x01,     // SetPlayerAirborne: nothing under the feet, or rising through the ground
    Landed = 0x02,    // FinishPlayerLanding: on a ground tile or a platform
    // 03h (Landed | InAir): a side tile's ground handler lifted a hero who had landed in the same
    // pass. No reader takes it as either.
    AboveMap = 0xFF,  // above the map: no tile to touch
};

// The hero's health: whole hearts (the HUD's three) and the pieces of food toward the next one.
// Six pieces make a heart (the food pickup); a drain takes one piece, and with none left a heart
// breaks into its six pieces and one of them goes. When each part is reset is the reset
// routines' business, not this struct's: the hearts are set to kFullHearts at every level start
// and respawn (reset_level_state; the original keeps Energy outside the per-life block) and to 0
// when a life is lost (kill_player); the pieces are cleared with the per-life block and by the
// energy scatter, and a lost life keeps them until the respawn.
struct PlayerHealth {
    static constexpr u8 kFullHearts = 3;       // a life starts with them; food and the energy pickup stop there
    static constexpr u8 kPiecesPerHeart = 6;   // food pieces per heart, and bones per heart in the scatter
    // What a drain past the last piece leaves: a heart broken into its pieces, less the one taken.
    static constexpr u8 kPiecesOfBrokenHeart = kPiecesPerHeart - 1;

    u8 hearts = 0;   // Energy: 0..3
    u8 pieces = 0;   // EnergyPieces: 0..5; at full hearts the food keeps counting them (wrapping at 256)

    // Both counts are bytes the original reads as signed: one taken from 0 wraps to FFh, which
    // is "below zero".
    static constexpr bool below_zero(u8 count) { return static_cast<i8>(count) < 0; }
};

// The hero's movement, actions and glider.
struct PlayerLife {
    u8 flight = 0;                    // PlayerAirFlags: kFlying, kFlightDive (player_internal.hpp)
    bool has_glider = false;          // PlayerAltModeFlag: the hero carries the hang glider
    u8 glider_lift = 0;               // MomentumCounter: the glider's frames of climb left after take-off
    u8 glider_run_up = 0;             // StrokeCounter: the glider's take-off run, frames at speed
    i16 last_land_y = 0;              // LastLandY: the hero's Y at his last landing
    u8 jump_frame = 0;                // JumpFrame: frames since the jump began (the arc's index)
    u8 fall_counter = 0;              // FallCounter: frames of falling
    u8 jump_cooldown = 0;             // JumpCooldown: frames on the ground before the next jump
    u8 landing_block_timer = 0;       // LandingBlockTimer: a release floor lets the hero through while set
    GroundContact ground_contact = GroundContact::None;   // AirborneFlag
    bool on_platform = false;         // PlayerOnPlatform: riding a moving platform
    i16 platform_delta_x = 0;         // PlatformDeltaX/Y: the ridden platform's last step
    i16 platform_delta_y = 0;
    u8 attack_recovery_timer = 0;     // AttackRecoveryTimer: no new action while set
    u8 charge_level = 0;              // ChargeLevel: the strike's charge
    u8 frame_flags_raw = 0;           // FrameFlagsRaw: the flags of the last animation step
    u8 attack_anim_lock = 0;          // AttackAnimLock: an attack's script runs on (its release flag)
    u8 action_ticks = 0;              // PlayerActionTicks: run and attack frames (out of breath)
    // HorizontalInputHeld: left or right held at the last update, as InputState::held_byte (the
    // byte, not a bool: the source can change before the trace prints it, a demo's last poll and
    // the front end's next one, with no reset in between). The game reads only whether it is 0.
    u8 horizontal_input_held = 0;
};

// HScrollDir: the side the original camera's horizontal follow scrolls toward.
enum class FollowDir : u8 {
    Idle = 0,
    Right = 0x01,
    Left = 0x02,      // the follow takes any value but Idle and Right as Left
};

// The original camera's follow (camera.cpp).
struct CameraFollow {
    u8 fine_scroll = 0;               // FineScroll: the view's pixel offset below CameraRow
    u8 scroll_follow_gate = 0;        // ScrollFollowGate: nonzero holds the camera (a locked room)
    FollowDir h_scroll_dir = FollowDir::Idle;   // HScrollDir
    u8 v_scroll_active = 0;           // VScrollActive: the vertical follow's trigger count (0 idle)
    i16 v_scroll_target_row = 0;      // VScrollTargetRow: the hero's row in the view it moves toward
};

// The screen shake (update_camera_shake).
struct ScreenShake {
    u8 magnitude = 0;                 // ShakeMagnitude: 2 and up shakes, one less per player update
    i16 rows = 0;                     // ShakeRows: the picture's shift down this frame (byte reads take the low byte)
};

enum class LightFade : u8 { Idle, Darken, Brighten };

// The switch and the palette have separate lifetimes. Leaving a dark room brightens the
// picture during the iris while the switch stays off until the next level reset.
struct Lights {
    LightFade fade = LightFade::Idle;
    u8 fade_step = 0;
    bool off = false;

    void begin_fade(LightFade direction) {
        fade = direction;
        fade_step = 0;
    }
};

// The BONUS letters' reward (level_rewards.cpp).
struct BonusReward {
    u8 flash_timer = 0;               // BonusFlashTimer: the BONUS letters flash while set
};

// EndSignal: the game ends.
enum class GameEnd : u8 {
    None = 0,
    GameOver = 0x01,                  // F2, a key in a demo or its log's end, a death with no life left
    Ending = 0xFF,                    // the hero left the view in the final run: the ending follows
};

// LevelEndMode: the level ends. UpdateLevelState takes every value above Exit as a warp.
enum class LevelEnd : u8 {
    None = 0,
    Exit = 0x01,                      // through the open exit
    Warp = 0xFF,                      // through a warp
};

// RespawnState: the countdown from a lost life to the respawn. A lost life starts it at 2; every
// player update after the pause counts it down to 0; the frame that ends with it at 1 respawns
// (UpdateLevelState). While it runs the hero takes no hits and the HUD's energy is not redrawn.
struct RespawnCountdown {
    static constexpr u8 kStart = 2;
    u8 frames = 0;

    constexpr bool running() const { return frames != 0; }
    constexpr bool due() const { return frames == 1; }
    constexpr void start() { frames = kStart; }
    constexpr void tick() { frames = sat_dec8(frames); }
    // F1's shortcut: one step, without the floor at 0 (from 0, when F1 found no life to give up,
    // it wraps to FFh, as in the original).
    constexpr void skip_frame() { frames = static_cast<u8>(frames - 1); }
};

// How this life or the level ends: requested by the frame's rules, acted on by UpdateLevelState
// at the end of the frame (play_level_state.cpp).
struct LifeOutcome {
    RespawnCountdown respawn{};       // RespawnState
    GameEnd game_end = GameEnd::None;          // EndSignal
    LevelEnd level_end = LevelEnd::None;       // LevelEndMode
};

// The frame counters.
struct FrameClock {
    u16 sprite_pass_counter = 0;      // SpritePassCounter: +1 per sprite pass (byte reads take the low byte)
    u8 anim_tick_counter = 0;         // AnimTickCounter: the tile animation's pace
    u8 frame_kept_pace = 0;           // FrameKeptPace: frames presented on time in a row
};

// The world around the hero.
struct WorldLife {
    u16 enemy_transform_timer = 0;    // EnemyTransformTimer: the utensils' transformation (byte reads take the low byte)
    u8 spawn_side_toggle = 0;         // SpawnSideToggle: the side the next dropped creature comes from
    u16 snow_wind = 0;                // SnowWind: the wind's strength
};

// Kept for the trace: per-life values the original writes and nothing in the game reads. They
// are written where the original writes them only because the trace prints them; they go when
// it stops printing them.
struct TraceOnlyLife {
    u16 state_frame_counter = 0;      // StateFrameCounter: frames in the current player state
    u8 unused_countdown = 0;          // UnusedCountdown: counted down, never set
    u8 vertical_input_held = 0;       // VerticalInputHeld: up or down held at the last update (as horizontal_input_held)
    bool bonus_complete = false;      // BonusCompleteFlag: all five BONUS letters taken
};

struct PerLifeBlock {
    PlayerHealth health{};
    PlayerLife player{};
    CameraFollow follow{};
    ScreenShake shake{};
    Lights lights{};
    BonusReward bonus{};
    LifeOutcome outcome{};
    FrameClock clock{};
    WorldLife world{};
    TraceOnlyLife trace_only{};
};

// ---- F: the rest of the per-life state (ResetLevelState) ------------------------------------

// The wind script's place (wind.hpp): set to the level's script at every level load, level start
// and respawn.
struct WindLife {
    WindScriptRef entry{};   // ScriptPointer: the running entry (tables::kLevelWindScript[level] at the start)
    u16 frames = 0;          // ScriptFrameCounter: frames since the start, +1 per wind step (wraps)
};

struct LifeState {
    u8 dust_head = 0;                 // PopupRingHead: the dust's next slot 0..4 (render slot 6 = dust slot 0)
    WindLife wind{};
    std::array<u16, kFlakeCount> flake_table{};          // FlakeTable (512 wind draws)
    std::array<Fly, kFlyCount> flies{};      // 0x55AA words when free
    std::array<RopeDot, kRopeDotCount> rope_dots{};   // DebrisRecord
    // The widescreen simulation's one-pass point records after the 20 originals (pools.hpp).
    std::array<RopeDot, kWidePointMax - kRopeDotCount> wide_rope_dots{};
    std::array<TreeLeaf, kTreeLeafCount> tree_leaves{};  // L5Projectile: the level-5 tree's falling leaves
};

struct Camera {                       // camera.md; F/L
    u16 camera_col = 0;               // CameraCol: the view's left tile column
    u16 camera_row = 0;               // CameraRow: the tile row at the view's top (the view starts FineScroll px below it)

    // The column and row as the original's byte reads take them (a map column or row is a byte).
    constexpr u8 col_byte() const { return lo8(camera_col); }
    constexpr u8 row_byte() const { return lo8(camera_row); }
    // The world pixel of the camera's tile column and row: the view's top-left without the fine
    // scroll and the modern camera's fine X (camera_px_x/y in view.hpp add them). Not wrapped.
    constexpr int col_px() const { return camera_col * 16; }
    constexpr int row_px() const { return camera_row * 16; }
};

// ---- L*: boss fight workspace (never reset; bosses.md 2) --------------------------------------
//
// The gorilla's record in the level block (LevelBlock::boss: its arena, position, energy and
// state) is restored from the level's template at every respawn; the workspace below is not,
// except `fight`, which is reset with the per-life state.

// The gorilla's motion and temper, reset with the per-life state (reset_life_block; the original
// keeps them in that block).
struct GorillaFight {
    u8 aggression = 0;                // BossCounter: grows as the gorilla is provoked, 0 calms it
    i16 vel_x = 0;                    // BossVelX/Y: 1/16 px per frame (y: negative is up)
    i16 vel_y = 0;
    BossAnimRef anim_latch = kNoBossAnim;   // BossAnimLatch: the script the cursor last restarted on
};

struct BossWorkspace {
    GorillaFight fight{};
    u16 boss_state_timer = 0;         // BossStateTimer: frames in the gorilla's current state
    u8 boss_op_byte = 0;              // BossOpByte: the animation op last run (its pose | kLoweredPose)
    bool boss_mirrored = false;       // BossMirrored: the player is to the right (the parts mirror)
    u16 boss_dist_x = 0;              // BossDistX: |player X - gorilla X| this frame (16-bit), read by its states
    u16 boss_hit_tick = 0;            // BossHitTick: SpritePassCounter at the last hit on the head (the hit cooldown)
    BossAnimRef boss_anim_cursor = tables::kBossAnimDormant;  // the animation script's next op (image: kBossAnimDormant)
    BossAnimRef boss_anim_request = kNoBossAnim;              // BossAnimPtr: the script the state asks for this frame (image 0x0000)
    std::array<BossPose, kBossPoseCount> boss_pose{};         // BossPart0..4 X/Y/Frame
    u8 boss_strike_arm_slot = kBossPartUnset;   // render slot number 103..107 (image 0x0000)
    u8 boss_guard_arm_slot = kBossPartUnset;
    u8 boss_head_slot = kBossPartUnset;
};

// ---- L5: level-5 sequence (TryCaveTrigger level 5; bosses.md 3) -------------------------------

// Level5Phase: the part of the tree the hero must hit, in the fight's order. The original's
// word has only its low byte written, and its high byte is always 0 (the image's 0, then only a
// fight's start and the step from one phase to the next change it, 0..3), so a fight's start
// writes the whole word here.
enum class TreePhase : u16 {
    Foliage = 0,
    BranchB = 1,
    BranchA = 2,      // the last phase
    Defeated = 3,     // the fight is over: its update, and the tower's chargers, stop
};
constexpr unsigned index_of(TreePhase p) { return static_cast<unsigned>(p); }

// The tree (game/boss_level5.cpp; start_tree_fight sets these when the hero enters its arena).
struct Level5State {
    u8 tree_hit_recoil = 0;      // frames left of the recoil after a hit (6 down)
    u8 tree_hits_left = 0;       // hits that end this phase (5, then 7)
    TreePhase tree_phase = TreePhase::Foliage;
    u8 tree_foliage_frame = 0;   // the foliage's frame 0..2 (it sways every 4 sprite passes)
    u8 tree_branch_b_pose = 0;   // the branches' poses: 0..2 in the cycle, 3 after a hit
    u8 tree_branch_a_pose = 0;
    u8 tree_step_timer = 0;      // frames to the next pose step (or of the rest)
    u8 tree_steps_left = 0;      // pose steps before the next rest

    constexpr bool tree_defeated() const { return tree_phase == TreePhase::Defeated; }
};

// ---- F*: level-9 script workspace (bosses.md 4) ---------------------------------------------

// The minotaur's script (game/boss_level9.cpp).
struct Level9State {
    Level9ScheduleRef level9_schedule_cursor{};   // the schedule entry next run (image: entry 0)
    u8 level9_repeats_left = 0;                   // runs of the current script still to go
    u8 level9_hit_cycle = 0;                      // hits mod 4: every fourth runs its own script
    Level9ScriptRef level9_script = tables::kLevel9ScriptIdle;  // the script running (image: kLevel9ScriptIdle; 0xFFFF after the reset)
    u16 level9_boss_energy = 0;                   // the hits decrement the low byte only
};

// ---- T: the original's parameter and result words -------------------------------------------
//
// The original passes these between routines in its data segment. The game passes them as
// parameters and return values; the words are kept here, written where the original writes them,
// only because the trace observes them. Nothing in the game reads them, except LastDebrisSlot:
// with a full popup pool the original reads a stale one (kill_creature's quirk).
// (FollowerOverlapMode is not kept: it is the Reach argument of test_hitbox_overlap, and the
// original sets it back to 0 before every observation.)

struct Scratch {
    u8 landing_flag = 0;              // LandingFlag / LandingDepth: the last hitbox test's Overlap
    u8 landing_depth = 0;
    u8 last_spawned_child = kLastSpawnedUnset;  // LastSpawnedChild: the last creature placed (written before the charger's ground search)
    i16 effect_origin_x = 0;          // EffectOriginX/Y, EffectFrame: the last Burst
    i16 effect_origin_y = 0;
    u16 effect_frame = 0;
    u8 last_popup_slot = kLastPopupUnset;  // LastDebrisSlot: popup 0..15; stale when the pool is full
    u8 script_frame_flags = 0;        // ScriptFrameFlags (F*): the events of the last creature script step

    static constexpr u8 kLastPopupUnset = 0xFF;  // image 0x0000: no popup allocated yet (STATE_MAP)
    static constexpr u8 kLastSpawnedUnset = 0xFF;  // image 0x0000: no creature spawned yet
};

// ---- the checkpoint-restart snapshot (RestartFromCheckpoint; level.c) --------------------------
// The original stores it over ItemTallyCounts..ItemTotal and CellChangeMarks; here it has fields
// of its own (STATE_MAP.md "Aliasing").

struct RespawnSnapshot {
    std::array<u16, assets::kPickupCount> source_frames{};   // effect source +4 words
    std::array<u8, assets::kCellChangeCount> cell_live{};          // 1 = cell word != 0xFFFF
};

// ---- presentation state the simulation drives (DAC) ------------------------------------------

struct VideoState {                   // S: the display as the game last programmed it
    std::array<assets::Rgb6, 256> dac{};   // the VGA DAC (the fades read it back)
    bool display_blanked = false;
};

// ---- S: audio device state the game logic reads (audio.md 5) ---------------------------------

inline constexpr std::size_t kResourceSlotCount = 18;

struct AudioState {
    // ResourceFlags: bit 01h = active music slot (ActivateResourceSlot skips an active slot),
    // 08h = pinned; bits 02h/04h (cache location) are platform and ignored. Image values.
    std::array<u8, kResourceSlotCount> resource_flags = {0x00, 0x02, 0x02, 0x00, 0x00, 0x08, 0x0A, 0x08, 0x08,
                                                         0x00, 0x00, 0x08, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00};
    u8 sound_state = 0;               // SoundState: bit 0 output on (F3), bit 1 module started
};

// ---- the whole state -------------------------------------------------------------------------

// Logical tile walks retain the original stale summaries that affect scrolling and animation.
inline constexpr u16 kRedrawRequest = 0x55AA;
inline constexpr u16 kRedrawRequestAtLoad = 0xAA55;

struct TileViewState {
    u16 prev_camera_col = 0;
    u16 prev_camera_row = 0;
    u8 visible_tile_flags = 0;
    u8 overlay_tiles_in_view = 0;    // GridDirtyFlag: nonzero selects coarse vertical steps
    u8 animated_tiles_in_view = 0;   // AnimVisibleFlag: gates the animation clock
    u8 scroll_anim_counter = 0;
    void request_full_redraw() { prev_camera_col = kRedrawRequest; }
};

struct GameState {
    // S
    Clocks clocks{};
    Rng rng{};
    SessionState session{};
    VideoState video{};
    AudioState audio{};
    // T
    InputState input{};
    // G* / G
    InputLog input_log{};
    GameProgress game{};
    // L
    LevelState level{};
    // F: the level block in play. ResetLevelState restores it from LevelState::block_template at
    // every level start and respawn, and the frame's rules change it in place: a spawner's timer,
    // its retirement, its parameters and its flags (busy, climbing, and the placement flags it
    // is given, which replace the loaded ones), the triggers, the cell changes, the gorilla's
    // record. It stays one assets::LevelBlock, the loaded type: the loaded bytes are only its
    // first state, and the trace prints its records as the original lays them out.
    assets::LevelBlock live{};
    PerLifeBlock per_life{};
    LifeState life{};
    Camera camera{};
    RenderSlots slots{};
    // L*, L5, F*
    BossWorkspace boss{};
    Level5State level5{};
    Level9State level9{};
    // T
    Scratch scratch{};
    RespawnSnapshot respawn{};
    // X: screen bodies of reused render slots
    ScreenSlotBodies screens{};
    // extension state of the runtime play flow, the screens and the presentation bookkeeping
    PlayFlowState flow{};
    FrontendState frontend{};
    SceneKind active_surface = SceneKind::None;  // the logical screen at the last page switch
    TileViewState tile_view{};
    PresentState present{};
    // the simulation's view geometry and the optional widescreen simulation (view.hpp)
    ViewState view{};
    // the optional responsive controls (controls.hpp)
    ResponsiveControls controls{};
};

// ---- reset helpers (game-state.md 2; pure data) -----------------------------------------------

// ResetLevelState step 1: the per-life block = 0 (the per-life state and the gorilla's fight).
inline void reset_life_block(GameState& s) {
    s.per_life = PerLifeBlock{};
    s.boss.fight = GorillaFight{};
}

// ResetRenderSlots: slots 1..115 all 0, then every frame word 0xFFFF and blink 0, then
// PlayerX/Y = LevelStartX/Y. Slot 0 keeps x, y (and its body, which it does not have).
inline void reset_render_slots(GameState& s) {
    const SlotHeader keep0 = s.slots.overlay;
    s.slots = RenderSlots{};
    s.screens = ScreenSlotBodies{};
    s.slots.overlay.x = keep0.x;
    s.slots.overlay.y = keep0.y;
    for (unsigned i = 0; i < kWideSlotCount; ++i) {   // the widescreen extensions with them
        SlotHeader& h = s.slots.header(i);
        h.frame = kSlotFree;
        h.blink = 0;
    }
    s.slots.player.anim_cursor = tables::kNoPlayerAnim;   // PlayerAnimPtr 0x0000
    s.slots.player.x = s.live.header.level_start_x;
    s.slots.player.y = s.live.header.level_start_y;
}

// ResetLevelState step 2: the template -> the live block.
inline void restore_level_block(GameState& s) { s.live = s.level.block_template; }

// ResetLevelState: DebrisRecord 78h bytes FFh (every field -1, the angle FFh).
inline void free_chain_dots(GameState& s) {
    for (RopeDot& d : s.life.rope_dots) d = RopeDot{kRopeDotFree, -1, 0xFF, -1};
    for (RopeDot& d : s.life.wide_rope_dots) d = RopeDot{kRopeDotFree, -1, 0xFF, -1};
}

// ResetLevelState: L5Projectile 37h bytes FFh (every field -1, the frame 0xFFFF = free).
inline void free_tree_leaves(GameState& s) {
    for (TreeLeaf& p : s.life.tree_leaves) p = TreeLeaf{-1, -1, kSlotFree, -1, -1, -1};
}

// ResetLevelState: flies 50h words 0x55AA, so each byte field holds AAh (-56h) or 55h.
inline void reset_flies(GameState& s) {
    for (Fly& f : s.life.flies) f = Fly{kFlyFree, kFlyFree, -0x56, 0x55, -0x56, 0x55};
}

// LevelStart tail: PlayerBoxSpawnIndex = 0, SpawnSideToggle = 0, wind generator re-seeded,
// LastScanCode = 0.
inline void level_start_tail_reset(GameState& s) {
    s.level.player_box_spawn_index = 0;
    s.per_life.world.spawn_side_toggle = 0;
    s.rng.wind_rand_a = 0x05;
    s.rng.wind_rand_b = 0x22;
    s.rng.wind_rand_c = 0x86;
    s.rng.wind_rand_word = 0xE58D;
    s.input.last_scan_code = 0;
}

// LevelRestart with a nonzero restart value (a new game).
inline void new_game_reset(GameState& s) {
    s.game.lives = 2;
    s.game.bonus_letter_mask = 0;
    s.game.player_attack_power = 0x14;
    s.game.player_weapon_type = 0;
    s.game.special_item_mask = 0;
}

// ResetItemTally into the game's data: the item tally counts = 0, ItemTotal = 0. Into the video
// memory (the exit path) only ItemTotal is cleared: pass clear_counts = false.
inline void reset_item_tally(GameState& s, bool clear_counts = true) {
    if (clear_counts) s.game.item_tally_counts.fill(0);
    s.game.item_total = 0;
}

// GameOverPath: PlayerFrameWord = 0Dh (the long fall's body, unmirrored), CurrentLevel = 0, Score = 0, ExtraLifeBlocks = 0,
// then ResetItemTally (into the game's data).
inline void game_over_path_reset(GameState& s) {
    s.slots.player.frame = kFrameFallingLong;
    s.game.current_level = 0;
    s.game.score = 0;
    s.game.extra_life_blocks = 0;
    reset_item_tally(s);
}

// RunFrontEnd live-game exit: the whole input log = 0x55AA words, then DemoStartLevel = CurrentLevel
// and DemoExpertFlag = ExpertFlag (the caller writes those two).
inline void fill_input_log_marker(GameState& s) {
    for (InputLogEntry& e : s.input_log.entries) e = InputLogEntry{0xAA, 0x55};
    s.input_log.demo_expert_flag = 0xAA;
    s.input_log.demo_start_level = 0x55;
}

}  // namespace pre2
