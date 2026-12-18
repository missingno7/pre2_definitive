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
#include "game/flow_state.hpp"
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
    u16 bridge_dip_cell = kNoBridgeDip;  // BridgeDipTile: the map cell of the dipped bridge tile
    AnimPhaseRef anim_remap_ptr{};    // AnimRemapPtr (image: phase table 0)
    u8 glider_pitch = 0x03;           // AltMomentumStep: the hang glider's tilt 0..6, 3 = level
    u16 last_effect_tick = 0;         // LastEffectTick: SpritePassCounter of the last cell-change effect
    VScrollStepRef vscroll_dirty_step_ptr{};  // VScrollDirtyStepPtr: image coarse; kFine when CpuClass >= 3
    // The word a null record pointer addresses (the start of the original's data, the last bytes
    // of its code segment: 0x5651, followed by 0x5756). Read as a script word through a null PlayerAnimPtr
    // and as the X of the record CeilingPushPtr (never set) points at; CeilingTileHeadBump can
    // move it by 16 (physics-and-collision.md 9; STATE_MAP "Open questions" 1).
    u16 null_record_x = 0x5651;
};

// ---- T: input (KeyboardIsr / PollInputState; input.md 2-5) ----------------------------------

struct Joystick {                     // CalibrateJoystick / ReadJoystickTimes (input.md 4); S
    u8 joystick_inhibit = 0;          // JoystickInhibit
    u16 joystick_timeout = 0;         // JoystickTimeout
    u16 joy_left_limit = 0;           // JoyLeftLimit, JoyUpLimit, JoyDownLimit, JoyRightLimit
    u16 joy_up_limit = 0;
    u16 joy_down_limit = 0;
    u16 joy_right_limit = 0;
    u8 joystick_shift = 0;            // JoystickShift: 0 port A, 2 port B, FFh none (reference: FFh)
    u8 joy_calibrate_tries = 0;       // JoyCalibrateTries
    u8 joy_shift_a = 0x00;            // JoyShiftA / JoyShiftB (swapped on each failed try)
    u8 joy_shift_b = 0x02;
};

struct InputState {
    std::array<u8, 128> key_down_table{};  // KeyDownTable: per scan code FFh = held, 00h = up (KeyDown* entries)
    u8 last_scan_code = 0;            // LastScanCode: last byte from the keyboard
    u8 input_fire = 0;                // InputFire..InputLeft: logical inputs, bit 0
    u8 input_look = 0;
    u8 input_up = 0;
    u8 input_down = 0;
    u8 input_right = 0;
    u8 input_left = 0;
    Joystick joystick{};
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
    u16 score_low = 0;                // ScoreLow / ScoreHigh
    u16 score_high = 0;
    std::array<u8, kItemTallyCount> item_tally_counts{};  // ItemTallyCounts (per level; ResetItemTally)
    u16 item_total = 0;               // ItemTotal
    u8 bonus_letter_mask = 0;         // BonusLetterMask
    u8 special_item_mask = 0;         // SpecialItemMask
    u8 player_weapon_type = 0x03;     // PlayerWeaponType (image 3; new game 0)
    u8 player_attack_power = 0;       // PlayerAttackPower (new game 14h)
    u8 current_level = 0;             // CurrentLevel
    u8 expert_mode = 0;               // ExpertMode

    // The score is a 32-bit count kept in two words; it wraps at 2^32 like the original's add/adc.
    constexpr u32 score() const { return u32{score_high} << 16 | score_low; }
    constexpr void add_score(u16 points) {
        const u32 sum = score() + points;
        score_low = static_cast<u16>(sum);
        score_high = static_cast<u16>(sum >> 16);
    }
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
    assets::LevelTileTables tables{};                 // 7E5E..815D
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
};

// ---- F: the per-life block (all 0 after ResetLevelState; game-state.md 4.2) -------------------
// Field order is the original order. Unlabelled, unread bytes of the block are not kept.

struct PerLifeBlock {
    u8 fine_scroll = 0;
    u8 has_glider = 0;                // 1 while the hero has the hang glider
    u8 glider_lift = 0;               // the glider's frames of climb left after take-off
    u8 player_air_flags = 0;
    u8 glider_run_up = 0;             // the glider's take-off run: frames at speed
    u8 energy_pieces = 0;
    i16 last_land_y = 0;
    u8 spawn_side_toggle = 0;
    u8 attack_recovery_timer = 0;
    u8 charge_level = 0;
    u8 frame_flags_raw = 0;
    u8 attack_anim_lock = 0;
    u8 jump_frame = 0;
    u8 fall_counter = 0;
    u8 player_action_ticks = 0;
    u8 anim_tick_counter = 0;
    u16 sprite_pass_counter = 0;      // byte reads take the low byte
    u8 scroll_follow_gate = 0;
    u8 horizontal_input_held = 0;
    u8 vertical_input_held = 0;
    u8 jump_cooldown = 0;
    u8 landing_block_timer = 0;
    u16 enemy_transform_timer = 0;    // byte reads take the low byte
    u8 respawn_state = 0;
    u8 end_signal = 0;
    u8 level_end_mode = 0;
    u8 frame_kept_pace = 0;
    u8 unused_countdown = 0;
    u8 shake_magnitude = 0;
    u16 state_frame_counter = 0;
    u8 h_scroll_dir = 0;
    u8 v_scroll_active = 0;
    i16 v_scroll_target_row = 0;
    u8 airborne_flag = 0;
    u16 snow_wind = 0;
    i16 shake_rows = 0;               // byte reads take the low byte
    i16 platform_delta_x = 0;
    i16 platform_delta_y = 0;
    u8 player_on_platform = 0;
    u8 bonus_complete_flag = 0;
    u8 bonus_flash_timer = 0;
    u8 fade_out_active = 0;
    u8 fade_in_active = 0;
    u8 palette_fade_step = 0;
    u8 lights_off_flag = 0;
    u8 boss_counter = 0;
    i16 boss_vel_x = 0;
    i16 boss_vel_y = 0;
    BossAnimRef boss_anim_latch = kNoBossAnim;   // 0x0000 after the reset
};

// ---- F: the rest of the per-life state (ResetLevelState) ------------------------------------

struct LifeState {
    u8 energy = 0;                    // Energy (3 after ResetLevelState)
    u8 popup_ring_head = 0;           // PopupRingHead: trail slot 0..4 (render slot 6 = trail 0)
    WindScriptRef script_pointer{};   // ScriptPointer = kLevelWindScript[level]
    u16 script_frame_counter = 0;     // ScriptFrameCounter
    std::array<u16, kFlakeCount> flake_table{};          // FlakeTable (512 wind draws)
    std::array<Fly, kFlyCount> flies{};      // 0x55AA words when free
    std::array<RopeDot, kRopeDotCount> rope_dots{};   // DebrisRecord
    // The widescreen simulation's one-pass point records after the 20 originals (pools.hpp).
    std::array<RopeDot, kWidePointMax - kRopeDotCount> wide_rope_dots{};
    std::array<L5Projectile, kL5ProjectileCount> l5_projectiles{};  // L5Projectile
};

struct Camera {                       // camera.md; F/L
    u16 camera_col = 0;               // CameraCol: tile column (byte reads = low byte)
    u16 camera_row = 0;               // CameraRow
    u8 grid_dirty_flag = 0;           // GridDirtyFlag (T, tick to tick)
    u8 anim_visible_flag = 0;         // AnimVisibleFlag (T): an animated tile is in view (AnimateTiles)
};

// ---- L*: boss fight workspace (never reset; bosses.md 2) --------------------------------------

struct BossWorkspace {
    u16 boss_state_timer = 0;
    u8 boss_op_byte = 0;
    u8 boss_mirrored = 0;
    u16 boss_dist_x = 0;
    u16 boss_hit_tick = 0;
    BossAnimRef boss_anim_cursor = tables::kBossAnimDormant;  // image: kBossAnimDormant
    BossAnimRef boss_anim_ptr = kNoBossAnim;                  // image 0x0000
    std::array<BossPose, kBossPoseCount> boss_pose{};         // BossPart0..4 X/Y/Frame
    u8 boss_strike_arm_slot = kBossPartUnset;   // render slot number 103..107 (image 0x0000)
    u8 boss_guard_arm_slot = kBossPartUnset;
    u8 boss_head_slot = kBossPartUnset;
};

// ---- L5: level-5 sequence (TryCaveTrigger level 5; bosses.md 3) -------------------------------

struct Level5State {
    u8 level5_hit_recoil = 0;
    u8 level5_hits_left = 0;
    u16 level5_phase = 0;
    u8 level5_foliage_frame = 0;
    u8 level5_branch_b_pose = 0;
    u8 level5_branch_a_pose = 0;
    u8 level5_step_timer = 0;
    u8 level5_steps_left = 0;
};

// ---- F*: level-9 script workspace (bosses.md 4) ---------------------------------------------

struct Level9State {
    Level9ScheduleRef level9_schedule_cursor{};               // image: entry 0
    u8 level9_repeats_left = 0;
    u8 level9_hit_cycle = 0;
    Level9ScriptRef level9_script_ptr = tables::kLevel9ScriptIdle;  // image: kLevel9ScriptIdle; 0xFFFF after the reset
    u16 level9_boss_energy = 0;       // byte decrement on the low byte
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
    static constexpr u8 kLastSpawnedUnset = 0xFF;  // image 0x0000: no child spawned yet
};

// ---- the checkpoint-restart snapshot (RestartFromCheckpoint; level.c) --------------------------
// The original stores it over ItemTallyCounts..ItemTotal and CellChangeMarks; here it has fields
// of its own (STATE_MAP.md "Aliasing").

struct RespawnSnapshot {
    std::array<u16, assets::kEffectSourceCount> source_frames{};   // effect source +4 words
    std::array<u8, assets::kCellChangeCount> cell_live{};          // 1 = cell word != 0xFFFF
};

// ---- presentation state the simulation drives (DAC) ------------------------------------------

struct VideoState {                   // S: the VGA DAC as last programmed (fades read it back)
    std::array<assets::Rgb6, 256> dac{};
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
    // F (template copy restored by ResetLevelState)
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
    PresentState present{};
    // the simulation's view geometry and the optional widescreen simulation (view.hpp)
    ViewState view{};
};

// ---- reset helpers (game-state.md 2; pure data) -----------------------------------------------

// ResetLevelState step 1: the per-life block = 0.
inline void reset_life_block(GameState& s) { s.per_life = PerLifeBlock{}; }

// ResetRenderSlots: slots 1..115 all 0, then every frame word 0xFFFF and blink 0, then
// PlayerX/Y = LevelStartX/Y. Slot 0 keeps x, y (and its body, which it does not have).
inline void reset_render_slots(GameState& s) {
    const SlotHeader keep0 = s.slots.attack;
    s.slots = RenderSlots{};
    s.screens = ScreenSlotBodies{};
    s.slots.attack.x = keep0.x;
    s.slots.attack.y = keep0.y;
    for (unsigned i = 0; i < kWideSlotCount; ++i) {   // the widescreen extensions with them
        SlotHeader& h = s.slots.header(i);
        h.frame = kSlotFree;
        h.blink = 0;
    }
    s.slots.player.anim_ptr = tables::kNoPlayerAnim;   // PlayerAnimPtr 0x0000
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
inline void free_l5_projectiles(GameState& s) {
    for (L5Projectile& p : s.life.l5_projectiles) p = L5Projectile{-1, -1, kSlotFree, -1, -1, -1};
}

// ResetLevelState: flies 50h words 0x55AA, so each byte field holds AAh (-56h) or 55h.
inline void reset_flies(GameState& s) {
    for (Fly& f : s.life.flies) f = Fly{kFlyFree, kFlyFree, -0x56, 0x55, -0x56, 0x55};
}

// The scalar part of ResetLevelState (after the block and slot steps): SubAnimKey = 0,
// PopupRingHead = trail 0, Energy = 3, Level9ScriptPtr = 0xFFFF, ScriptPointer =
// LevelScriptTable[level], ScriptFrameCounter = 0. (SubAnimKey is already 0 from the slot reset.)
inline void reset_level_scalars(GameState& s) {
    s.slots.player.sub_anim_key = 0;
    s.life.popup_ring_head = 0;
    s.life.energy = 3;
    s.level9.level9_script_ptr = kLevel9NotStarted;
    s.life.script_pointer = tables::kLevelWindScript[s.game.current_level];
    s.life.script_frame_counter = 0;
}

// LevelStart tail: PlayerBoxSpawnIndex = 0, SpawnSideToggle = 0, wind generator re-seeded,
// LastScanCode = 0.
inline void level_start_tail_reset(GameState& s) {
    s.level.player_box_spawn_index = 0;
    s.per_life.spawn_side_toggle = 0;
    s.rng.wind_rand_a = 0x05;
    s.rng.wind_rand_b = 0x22;
    s.rng.wind_rand_c = 0x86;
    s.rng.wind_rand_word = 0xE58D;
    s.input.last_scan_code = 0;
}

// LevelRestart with AX != 0 (new game).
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

// GameOverPath: PlayerFrameWord = 0Dh, CurrentLevel = 0, Score = 0, ExtraLifeBlocks = 0,
// then ResetItemTally (into the game's data).
inline void game_over_path_reset(GameState& s) {
    s.slots.player.frame = 0x000D;
    s.game.current_level = 0;
    s.game.score_low = 0;
    s.game.score_high = 0;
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

// TryCaveTrigger level 5: 69h bytes FFh at render slot 91 = slots 91..95 whole, slot 96 bytes +0..+0Eh
// (x, y, frame, link; its blink at +11h is kept).
inline void level5_fill_terrain_slots(GameState& s) {
    for (unsigned i = 0; i < 5; ++i) {
        TerrainSlot& t = s.slots.terrain[i];
        t.x = t.y = -1;
        t.frame = kSlotFree;
        t.link = TerrainRef{TerrainRef::kNone};
        t.blink = 0xFF;
    }
    TerrainSlot& t = s.slots.terrain[5];
    t.x = t.y = -1;
    t.frame = kSlotFree;
    t.link = TerrainRef{TerrainRef::kNone};
}

}  // namespace pre2
