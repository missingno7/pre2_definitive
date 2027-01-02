#include "ds_image.hpp"

#include <stdexcept>
#include <type_traits>
#include <variant>

#include "game/player.hpp"
#include "labels.hpp"

namespace pre2::headless {

namespace {

// ---- typed reference -> original DS pointer (STATE_MAP.md "Pointer-valued fields") -----------

u16 slot_addr(unsigned slot) { return static_cast<u16>(kRenderSlots + 0x12 * slot); }

u16 player_anim_ptr(tables::PlayerAnimRef r) {
    if (r == tables::kNoPlayerAnim) return 0x0000;
    if (r == kAfterOpeningCharge) return 0x0002;   // one step past ds:0000
    return static_cast<u16>(0x7B9F + 2 * r.index);
}
// kProjectileScripts holds the two scripts of WeaponOverlayRows: words 0..4 at 7AB2h (weapon 2),
// 5..9 at 7AFAh (weapon 3).
u16 projectile_script_ptr(tables::ProjectileScriptRef r) {
    if (r == kNoProjectileScript) return 0x0000;
    return r.index < 5 ? static_cast<u16>(0x7AB2 + 2 * r.index) : static_cast<u16>(0x7AFA + 2 * (r.index - 5));
}
u16 creature_script_ptr(tables::CreatureScriptRef r) { return static_cast<u16>(0xA863 + 2 * r.index); }
u16 game_over_path_ptr(tables::GameOverPathRef r) { return static_cast<u16>(0xB020 + 2 * r.index); }
u16 wind_script_ptr(tables::WindScriptRef r) { return static_cast<u16>(0x2D60 + 2 * r.index); }
u16 boss_anim_request(tables::BossAnimRef r) {
    if (r == kNoBossAnim) return 0x0000;
    return static_cast<u16>(0xA427 + r.index);
}
u16 level9_script(tables::Level9ScriptRef r) {
    if (r == kLevel9NotStarted) return 0xFFFF;
    return static_cast<u16>(0xA51B + r.index);
}
u16 boss_part_slot_ptr(u8 slot) { return slot == kBossPartUnset ? u16{0} : slot_addr(slot); }

u16 entity_addr(const GameState& s, u16 index) {
    u32 a = kEntityArena;
    for (u16 i = 0; i < index && i < s.live.spawners.records.size(); ++i) a += s.live.spawners.records[i].stride;
    return static_cast<u16>(a);
}

// MixedTileCount (2DF3h): ClassifyTileCache's last count, never read (STATE_MAP "not state"). Its
// final value is the highest masked class it handed out (classes count up from 2), or the
// initial 1 when no tile is masked.
u8 mixed_tile_count(const GameState& s) {
    u8 m = 1;
    for (u8 c : s.level.tile_class_table)
        if (c > m) m = c;
    return m;
}

// ---- labelled scalars ---------------------------------------------------------------------

struct Scalar {
    const char* name;
    u8 width;
    u32 (*get)(const GameState&);
    void (*set)(GameState&, u32);   // null: not pokeable
};

template<LightFade direction>
constexpr Scalar fade_flag(const char* label) {
    return {label, 1, [](const GameState& s) -> u32 { return s.per_life.lights.fade == direction; },
        [](GameState& s, u32 value) {
            LightFade& fade = s.per_life.lights.fade;
            if (static_cast<u8>(value) != 0) fade = direction;
            else if (fade == direction) fade = LightFade::Idle;
        }};
}

// A field's byte or word as the original stores it (a signed field reads as its bit pattern), and
// the word written back into the field's own type.
#define RW8(N, E) {N, 1, [](const GameState& s) -> u32 { return static_cast<u8>(E); }, [](GameState& s, u32 v) { (E) = static_cast<std::remove_cvref_t<decltype(E)>>(static_cast<u8>(v)); }}
#define RW16(N, E) {N, 2, [](const GameState& s) -> u32 { return static_cast<u16>(E); }, [](GameState& s, u32 v) { (E) = static_cast<std::remove_cvref_t<decltype(E)>>(static_cast<u16>(v)); }}
#define RO(N, W, E) {N, W, [](const GameState& s) -> u32 { return (E); }, nullptr}

const Scalar kScalars[] = {
    // core / input / progress
    RW8("CurrentLevel", s.game.current_level),
    RW8("ExpertMode", s.game.expert_mode),
    RW8("DemoPlayback", s.input_log.demo_playback),
    RW16("RandomSeed", s.rng.random_seed),
    RW8("WindRandA", s.rng.wind_rand_a),
    RW8("WindRandB", s.rng.wind_rand_b),
    RW8("WindRandC", s.rng.wind_rand_c),
    RW16("WindRandWord", s.rng.wind_rand_word),
    RW16("SlowTickCount", s.clocks.slow_tick_count),
    RW16("SlowTickCountHigh", s.clocks.slow_tick_count_high),
    RW16("LastFrameTick", s.clocks.last_frame_tick),
    RO("InputFire", 1, s.input.held_byte(s.input.input_fire)),
    RO("InputLook", 1, s.input.held_byte(s.input.input_look)),
    RO("InputUp", 1, s.input.held_byte(s.input.input_up)),
    RO("InputDown", 1, s.input.held_byte(s.input.input_down)),
    RO("InputRight", 1, s.input.held_byte(s.input.input_right)),
    RO("InputLeft", 1, s.input.held_byte(s.input.input_left)),
    RW8("LastScanCode", s.input.last_scan_code),
    RW16("InputLogCursor", s.input_log.input_log_cursor),
    RW8("DemoInputValue", s.input_log.demo_input_value),
    RW8("DemoRepeatCount", s.input_log.demo_repeat_count),
    RW8("Energy", s.per_life.health.hearts),
    RW8("Lives", s.game.lives),
    // The score's two words, as the original keeps it.
    {"ScoreHigh", 2, [](const GameState& s) -> u32 { return s.game.score >> 16; },
     [](GameState& s, u32 v) { s.game.score = (s.game.score & 0xFFFFu) | u32{static_cast<u16>(v)} << 16; }},
    {"ScoreLow", 2, [](const GameState& s) -> u32 { return s.game.score & 0xFFFFu; },
     [](GameState& s, u32 v) { s.game.score = (s.game.score & 0xFFFF0000u) | static_cast<u16>(v); }},
    RW16("ExtraLifeBlocks", s.game.extra_life_blocks),
    RW8("BonusLetterMask", s.game.bonus_letter_mask),
    RW8("SpecialItemMask", s.game.special_item_mask),
    RW8("PlayerWeaponType", s.game.player_weapon_type),
    RW8("PlayerAttackPower", s.game.player_attack_power),
    RW8("AltMomentumStep", s.session.glider_pitch),
    RW16("CheckpointX", s.level.checkpoint_x),
    RW16("CheckpointY", s.level.checkpoint_y),
    RW16("ItemTotal", s.game.item_total),
    RW16("SecretCellTotal", s.level.secret_cell_total),
    RW16("SecretCellsRevealed", s.level.secret_cells_revealed),
    RW16("LevelItemTotal", s.level.level_item_total),
    RW16("LevelItemsCollected", s.level.level_items_collected),
    // camera
    RW16("CameraCol", s.camera.camera_col),
    RW16("CameraRow", s.camera.camera_row),
    RW16("PrevCameraCol", s.tile_view.prev_camera_col),
    RW16("PrevCameraRow", s.tile_view.prev_camera_row),
    RW16("ColumnRing", s.present.column_ring),
    RW16("RowRing", s.present.row_ring),
    RW8("VisibleTileFlags", s.tile_view.visible_tile_flags),
    RO("MixedTileCount", 1, mixed_tile_count(s)),
    RW8("GridDirtyFlag", s.tile_view.overlay_tiles_in_view),
    RW8("ScrollAnimCounter", s.tile_view.scroll_anim_counter),
    RW8("AnimVisibleFlag", s.tile_view.animated_tiles_in_view),
    RO("AnimRemapPtr", 2, static_cast<u16>(0x6688 + 0x100 * s.session.tile_anim_phase.index)),
    RO("VScrollDirtyStepPtr", 2, static_cast<u16>(0x78C6 + s.session.vscroll_step_table.index)),
    RW8("MapRows", s.level.map_rows),
    RO("ScriptPointer", 2, wind_script_ptr(s.life.wind.entry)),
    RW16("ScriptFrameCounter", s.life.wind.frames),
    // misc
    RW16("BridgeDipTile", s.session.bridge_dip_cell),
    RO("PopupRingHead", 2, static_cast<u16>(slot_addr(kSlotDust0 + s.life.dust_head))),
    // FollowerOverlapMode: the Reach argument of test_hitbox_overlap; the original sets it to 1
    // only while UpdateFollowerSlots or the tree's hit test runs, so it is 0 at every observation.
    {"FollowerOverlapMode", 1, [](const GameState&) -> u32 { return 0; }, nullptr},
    RW16("LastEffectTick", s.session.last_effect_tick),
    RO("LastDebrisSlot", 2,
       s.last_popup_slot == GameState::kNoPreviousPopup ? u16{0} : slot_addr(kSlotPopup0 + s.last_popup_slot)),
    RO("PlayerBoxSpawnIndex", 2, static_cast<u16>(2 * s.level.player_box_spawn_index)),
    // the per-life block 6BC4h..6C0Bh
    RW8("FineScroll", s.per_life.follow.fine_scroll),
    RW8("PlayerAltModeFlag", s.per_life.player.has_glider),
    RW8("CurrentAnimId", s.slots.player.current_anim_id.value),
    RW8("MomentumCounter", s.per_life.player.glider_lift),
    RW8("PlayerAirFlags", s.per_life.player.flight),
    RW8("StrokeCounter", s.per_life.player.glider_run_up),
    RW8("EnergyPieces", s.per_life.health.pieces),
    RW16("LastLandY", s.per_life.player.last_land_y),
    RW8("SpawnSideToggle", s.per_life.world.spawn_side_toggle),
    RW8("AttackRecoveryTimer", s.per_life.player.attack_recovery_timer),
    RW8("ChargeLevel", s.per_life.player.charge_level),
    RW8("FrameFlagsRaw", s.per_life.player.frame_flags_raw),
    RW8("AttackAnimLock", s.per_life.player.attack_anim_lock),
    RW8("JumpFrame", s.per_life.player.jump_frame),
    RW8("FallCounter", s.per_life.player.fall_counter),
    RW8("PlayerActionTicks", s.per_life.player.action_ticks),
    RW8("AnimTickCounter", s.per_life.clock.anim_tick_counter),
    RW16("SpritePassCounter", s.per_life.clock.sprite_pass_counter),
    RW8("ScrollFollowGate", s.per_life.follow.scroll_follow_gate),
    RW8("HorizontalInputHeld", s.per_life.player.horizontal_input_held),
    RW8("JumpCooldown", s.per_life.player.jump_cooldown),
    RW8("LandingBlockTimer", s.per_life.player.landing_block_timer),
    RW16("EnemyTransformTimer", s.per_life.world.enemy_transform_timer),
    RW8("RespawnState", s.per_life.outcome.respawn.frames),
    RW8("EndSignal", s.per_life.outcome.game_end),
    RW8("LevelEndMode", s.per_life.outcome.level_end),
    RW8("FrameKeptPace", s.per_life.clock.frame_kept_pace),
    RW8("ShakeMagnitude", s.per_life.shake.magnitude),
    RW8("HScrollDir", s.per_life.follow.h_scroll_dir),
    RW8("VScrollActive", s.per_life.follow.v_scroll_active),
    RW16("VScrollTargetRow", s.per_life.follow.v_scroll_target_row),
    RW8("AirborneFlag", s.per_life.player.ground_contact),
    RW16("SnowWind", s.per_life.world.snow_wind),
    RW16("ShakeRows", s.per_life.shake.rows),
    RW16("PlatformDeltaX", s.per_life.player.platform_delta_x),
    RW16("PlatformDeltaY", s.per_life.player.platform_delta_y),
    RW8("PlayerOnPlatform", s.per_life.player.on_platform),
    RW8("BonusFlashTimer", s.per_life.bonus.flash_timer),
    fade_flag<LightFade::Darken>("FadeOutActive"),
    fade_flag<LightFade::Brighten>("FadeInActive"),
    RW8("PaletteFadeStep", s.per_life.lights.fade_step),
    RW8("LightsOffFlag", s.per_life.lights.off),
    RW8("BossCounter", s.boss.fight.aggression),
    RW16("BossVelX", s.boss.fight.vel_x),
    // the level block's boss record (91F7h..9202h), for scenario pokes
    RW16("BossEnergy", s.live.boss.boss_energy),
    RW16("BossVelY", s.boss.fight.vel_y),
    RO("BossAnimLatch", 2, boss_anim_request(s.boss.fight.anim_latch)),
    // boss workspace A3F7h..A426h
    RW16("BossStateTimer", s.boss.boss_state_timer),
    RW8("BossOpByte", s.boss.boss_op_byte),
    RW8("BossMirrored", s.boss.boss_mirrored),
    RW16("BossDistX", s.boss.boss_dist_x),
    RW16("BossHitTick", s.boss.boss_hit_tick),
    RO("BossAnimCursor", 2, boss_anim_request(s.boss.boss_anim_cursor)),
    RO("BossAnimPtr", 2, boss_anim_request(s.boss.boss_anim_request)),
    RW16("BossPart0X", s.boss.boss_pose[0].x), RW16("BossPart0Y", s.boss.boss_pose[0].y), RW16("BossPart0Frame", s.boss.boss_pose[0].frame),
    RW16("BossPart1X", s.boss.boss_pose[1].x), RW16("BossPart1Y", s.boss.boss_pose[1].y), RW16("BossPart1Frame", s.boss.boss_pose[1].frame),
    RW16("BossPart2X", s.boss.boss_pose[2].x), RW16("BossPart2Y", s.boss.boss_pose[2].y), RW16("BossPart2Frame", s.boss.boss_pose[2].frame),
    RW16("BossPart3X", s.boss.boss_pose[3].x), RW16("BossPart3Y", s.boss.boss_pose[3].y), RW16("BossPart3Frame", s.boss.boss_pose[3].frame),
    RW16("BossPart4X", s.boss.boss_pose[4].x), RW16("BossPart4Y", s.boss.boss_pose[4].y), RW16("BossPart4Frame", s.boss.boss_pose[4].frame),
    RO("BossStrikePartSlot", 2, boss_part_slot_ptr(s.boss.boss_strike_arm_slot)),
    RO("BossGuardPartSlot", 2, boss_part_slot_ptr(s.boss.boss_guard_arm_slot)),
    RO("BossWeakPartSlot", 2, boss_part_slot_ptr(s.boss.boss_head_slot)),
    // level 5 A324h..A32Dh
    RW8("Level5HitRecoil", s.level5.tree_hit_recoil),
    RW8("Level5HitsLeft", s.level5.tree_hits_left),
    RW16("Level5Phase", s.level5.tree_phase),
    RW8("Level5PartCFrame", s.level5.tree_foliage_frame),
    RW8("Level5PartBPose", s.level5.tree_branch_b_pose),
    RW8("Level5PartAPose", s.level5.tree_branch_a_pose),
    RW8("Level5StepTimer", s.level5.tree_step_timer),
    RW8("Level5StepsLeft", s.level5.tree_steps_left),
    // level 9
    RO("Level9ScheduleCursor", 2, static_cast<u16>(0xA4F9 + 4 * s.level9.level9_schedule_cursor.index)),
    RW8("Level9RepeatsLeft", s.level9.level9_repeats_left),
    RW8("Level9HitCycle", s.level9.level9_hit_cycle),
    RO("Level9ScriptPtr", 2, level9_script(s.level9.level9_script)),
    RW16("Level9BossEnergy", s.level9.level9_boss_energy),
};

#undef RW8
#undef RW16
#undef RO

const Scalar* find_scalar(const std::string& name) {
    for (const Scalar& sc : kScalars)
        if (name == sc.name) return &sc;
    return nullptr;
}

// ---- render slots -------------------------------------------------------------------------

void put_header(DsImage& d, u16 r, const SlotHeader& h) {
    d.w16(r, h.x);
    d.w16(static_cast<u16>(r + 2), h.y);
    d.w16(static_cast<u16>(r + 4), h.frame);
    d.w8(static_cast<u16>(r + 0x11), h.blink);
}

// The tree's branch A below pose 0: the game hides both parts; the original shows what it reads
// behind its pose table (ds:B079 and ds:B06D), far off the map.
void put_lost_branch(u8 pose, DsImage& d) {
    struct Part { i16 x, y; u16 frame; };   // without the in-view bit, which the sprite pass clears
    constexpr std::array<Part, 2> kRowFF{{{17709, 11565, 0x0D2D}, {11565, 11565, 0x0D2D}}};
    constexpr std::array<Part, 2> kRowFE{{{13620, 14134, 0x1938}, {11568, 11565, 0x412D}}};
    const auto& row = pose == 0xFF ? kRowFF : kRowFE;
    for (unsigned n = 0; n < row.size(); ++n) {
        const u16 r = slot_addr(kSlotBossPart0 + 4 - n);
        d.w16(r, as_unsigned(row[n].x));
        d.w16(static_cast<u16>(r + 2), as_unsigned(row[n].y));
        d.w16(static_cast<u16>(r + 4), row[n].frame);
    }
}

void put_slots(const GameState& s, const TraceHistory& history, DsImage& d) {
    const RenderSlots& rs = s.slots;
    for (unsigned i = 0; i < kSlotCount; ++i) put_header(d, slot_addr(i), rs.header(i));
    const SlotHeader& branch = rs.header(kSlotBossPart0 + 4);
    if (history.tree_branch_a_pose >= 0xFE && branch.is_free() && branch.x != 0) put_lost_branch(history.tree_branch_a_pose, d);
    {
        const PlayerSlot& p = rs.player;
        const u16 r = slot_addr(kSlotPlayer);
        d.w16(static_cast<u16>(r + 6), p.vel_x);
        d.w8(static_cast<u16>(r + 8), p.motion_shift);
        d.w16(static_cast<u16>(r + 9), p.facing);
        d.w8(static_cast<u16>(r + 0x0B), p.current_anim_id.value);
        d.w16(static_cast<u16>(r + 0x0C), player_anim_ptr(p.anim_cursor));
        d.w16(static_cast<u16>(r + 0x0E), p.vel_y);
        d.w8(static_cast<u16>(r + 0x10), index_of(p.sub_anim_key));
    }
    for (unsigned k = 0; k < kProjectileSlots; ++k) {
        const ProjectileSlot& p = rs.projectiles[k];
        const u16 r = slot_addr(kSlotProjectile0 + k);
        d.w16(static_cast<u16>(r + 6), p.vel_x);
        d.w8(static_cast<u16>(r + 8), p.kind);
        d.w16(static_cast<u16>(r + 0x0C), projectile_script_ptr(p.script));
        d.w16(static_cast<u16>(r + 0x0E), p.vel_y);
    }
    for (unsigned k = 0; k < kCreatureSlots; ++k) {
        const CreatureSlot& c = rs.creatures[k];
        const u16 r = slot_addr(kSlotCreature0 + k);
        d.w16(static_cast<u16>(r + 6), entity_addr(s, c.owner.index));
        d.w16(static_cast<u16>(r + 8), c.vel_x);
        d.w16(static_cast<u16>(r + 0x0A), c.vel_y);
        d.w16(static_cast<u16>(r + 0x0C), creature_script_ptr(c.script));
        d.w8(static_cast<u16>(r + 0x0E), c.state);
        d.w8(static_cast<u16>(r + 0x0F), c.hit_points);
        d.w8(static_cast<u16>(r + 0x10), c.hit_counter);
    }
    for (unsigned k = 0; k < kPoolSlots; ++k) {
        const PoolSlot& p = rs.pool[k];
        const u16 r = slot_addr(kSlotPool0 + k);
        d.w16(static_cast<u16>(r + 6), p.vel_x);
        d.w16(static_cast<u16>(r + 9), p.link == PickupRef{} ? u16{0xFFFF} : static_cast<u16>(kEffectSources + 7 * p.link.index));
        d.w16(static_cast<u16>(r + 0x0C), p.life);
        d.w16(static_cast<u16>(r + 0x0E), p.vel_y);
    }
    for (unsigned k = 0; k < kPopupSlots; ++k) d.w16(static_cast<u16>(slot_addr(kSlotPopup0 + k) + 0x0C), rs.popups[k].life);
    // Slots 98..102 share the type but are the falling leaves of level 5: only X, Y and the frame
    // are copied there (UpdateLevel5Sequence), no link.
    for (unsigned k = 0; k < kTerrainDrawSlots; ++k) {
        const TerrainSlot& t = rs.terrain[k];
        const u16 link = t.link.index == 0xFFFF ? u16{0xFFFF} : static_cast<u16>(kTerrain + 0x0F * t.link.index);
        d.w16(static_cast<u16>(slot_addr(kSlotTerrain0 + k) + 9), link);
    }
    // Screen bodies (STATE_MAP "Render slot aliasing"): the game-over screen leaves its letter
    // and item bodies in slots 1..8 and 31..33 until the next ResetRenderSlots clears them.
    const ScreenSlotBodies& sb = s.screens;
    bool game_over_items = false;
    for (const GameOverItemBody& it : sb.game_over_items) game_over_items |= it.path.index != 0 || it.dy != 0 || it.phase != 0;
    if (game_over_items) {
        for (unsigned k = 0; k < sb.game_over_items.size(); ++k) {
            const GameOverItemBody& it = sb.game_over_items[k];
            const u16 r = slot_addr(31 + k);
            d.w16(static_cast<u16>(r + 6), as_unsigned(it.dy));
            d.w8(static_cast<u16>(r + 8), it.phase);
            d.w16(static_cast<u16>(r + 0x0C), game_over_path_ptr(it.path));
        }
        for (unsigned k = 0; k < sb.game_over_letter_sway.size(); ++k)
            d.w16(static_cast<u16>(slot_addr(1 + k) + 0x0E), sb.game_over_letter_sway[k]);
        // CopySpriteRecord (screens_gameover.cpp archive_item): a live slot 11 + i is the whole
        // record of item i, copied after the item's last update (the item slot is then hidden).
        for (unsigned i = 0; i < 2; ++i) {
            const u16 dst = slot_addr(kSlotCreature0 + i);
            if (d.r16(static_cast<u16>(dst + 4)) == kSlotFree) continue;
            const u16 src = slot_addr(31 + i);
            for (u16 b = 6; b < 0x11; ++b) d.w8(static_cast<u16>(dst + b), d.r8(static_cast<u16>(src + b)));
        }
    }
}

// ---- the live level block 815Eh..9202h --------------------------------------------------

void put_spawner_params(DsImage& d, u16 p, const assets::SpawnerParams& params) {
    std::visit(
        [&](const auto& k) {
            using T = std::decay_t<decltype(k)>;
            if constexpr (std::is_same_v<T, assets::KindRopeBob>) {
                d.w8(p, k.depth);
                d.w8(static_cast<u16>(p + 1), k.speed);
            } else if constexpr (std::is_same_v<T, assets::KindRopeWalker>) {
                d.w8(p, k.range);
            } else if constexpr (std::is_same_v<T, assets::KindPendulum>) {
                d.w8(p, k.radius);
                d.w8(static_cast<u16>(p + 1), k.amplitude);
                d.w8(static_cast<u16>(p + 2), k.angle);
                d.w8(static_cast<u16>(p + 3), k.rate);
            } else if constexpr (std::is_same_v<T, assets::KindPouncer>) {
                d.w8(p, k.range_x);
                d.w8(static_cast<u16>(p + 1), k.range_y);
                d.w8(static_cast<u16>(p + 2), k.speed);
            } else if constexpr (std::is_same_v<T, assets::KindWanderer>) {
                d.w8(p, k.range);
                d.w8(static_cast<u16>(p + 1), k.vel_x);
                d.w8(static_cast<u16>(p + 2), k.vel_y);
                d.w8(static_cast<u16>(p + 3), k.replan);
                d.w16(static_cast<u16>(p + 4), k.acc_x);
                d.w16(static_cast<u16>(p + 6), k.acc_y);
            } else if constexpr (std::is_same_v<T, assets::KindDiver>) {
                d.w8(p, k.range_x);
                d.w8(static_cast<u16>(p + 1), k.speed);
            } else if constexpr (std::is_same_v<T, assets::KindHopper>) {
                d.w8(p, k.range_x);
                d.w8(static_cast<u16>(p + 1), k.jump_speed);
                d.w8(static_cast<u16>(p + 2), k.speed_x);
                d.w8(static_cast<u16>(p + 3), k.range_y);
            } else if constexpr (std::is_same_v<T, assets::KindPatroller>) {
                d.w16(p, k.left_x);
                d.w16(static_cast<u16>(p + 2), k.right_x);
                d.w8(static_cast<u16>(p + 4), k.speed);
                d.w8(static_cast<u16>(p + 5), k.max_speed);
            } else if constexpr (std::is_same_v<T, assets::KindCharger>) {
                d.w8(p, k.speed);
            } else if constexpr (std::is_same_v<T, assets::KindAmbusher>) {
                d.w8(p, k.speed_x);
                d.w8(static_cast<u16>(p + 1), k.jump_speed);
                d.w8(static_cast<u16>(p + 2), k.fall_cap);
            } else if constexpr (std::is_same_v<T, assets::KindRoller>) {
                d.w8(p, k.speed);
            }
        },
        params);
}

void put_level_block(const GameState& s, const assets::LevelAssets* level, DsImage& d) {
    if (level) {
        const std::vector<u8>& raw = level->file.state;
        for (std::size_t i = 0; i < raw.size() && kStateBlock + i < 0x10000; ++i) d.w8(static_cast<u16>(kStateBlock + i), raw[i]);
    }
    const assets::LevelBlock& b = s.live;
    d.w16(0x815E, b.header.camera_band_top_row);
    d.w16(0x8160, as_unsigned(b.header.level_start_x));
    d.w16(0x8162, as_unsigned(b.header.level_start_y));
    d.w16(0x8164, b.header.camera_right_limit_col);
    d.w8(0x8166, b.header.level_flags.bits);
    for (unsigned i = 0; i < b.tile_foreground_graphic.size(); ++i) d.w16(static_cast<u16>(0x8167 + 2 * i), b.tile_foreground_graphic[i]);
    for (unsigned i = 0; i < b.cave_triggers.size(); ++i) {
        const assets::CaveTrigger& c = b.cave_triggers[i];
        const u16 r = static_cast<u16>(kCaveTriggers + 7 * i);
        d.w16(r, c.source_tile);
        d.w16(static_cast<u16>(r + 2), c.camera);
        d.w16(static_cast<u16>(r + 4), c.dest);
        d.w8(static_cast<u16>(r + 6), c.gate);
    }
    for (unsigned i = 0; i < b.proximity_triggers.size(); ++i) {
        const assets::ProximityTrigger& p = b.proximity_triggers[i];
        const u16 r = static_cast<u16>(kProxTriggers + 0x0A * i);
        d.w16(r, p.map_offset);
        d.w8(static_cast<u16>(r + 2), p.cols);
        d.w8(static_cast<u16>(r + 3), p.rows);
        d.w16(static_cast<u16>(r + 4), p.state);
        const int rises = s.level.block_template.proximity_triggers[i].steps - p.steps;
        d.w16(static_cast<u16>(r + 6), static_cast<u16>(0xFFFF - rises * p.cols));   // the original's fill cursor
        d.w8(static_cast<u16>(r + 8), p.steps);
    }
    {
        u32 a = kEntityArena;
        for (u16 i = 0; i < b.spawners.count; ++i) {
            const assets::Spawner& e = b.spawners.records[i];
            const u16 r = static_cast<u16>(a);
            d.w8(r, e.stride);
            d.w8(static_cast<u16>(r + 1), e.raw_kind());
            d.w16(static_cast<u16>(r + 2), e.sprite);
            d.w8(static_cast<u16>(r + 4), e.flags);
            d.w8(static_cast<u16>(r + 5), e.hp);
            d.w8(static_cast<u16>(r + 6), e.period);
            d.w8(static_cast<u16>(r + 7), e.timer);
            d.w8(static_cast<u16>(r + 8), e.score_class);
            d.w16(static_cast<u16>(r + 9), e.x);
            d.w16(static_cast<u16>(r + 0x0B), e.y);
            put_spawner_params(d, static_cast<u16>(r + 0x0D), e.params);
            a += e.stride;
        }
    }
    d.w16(0x8C89, b.sprite_banks.sprite_bank_a);
    d.w16(0x8C8B, b.sprite_banks.sprite_bank_b);
    for (unsigned i = 0; i < b.cell_changes.size(); ++i) {
        const assets::CellChange& c = b.cell_changes[i];
        const u16 r = static_cast<u16>(kSecretCells + 5 * i);
        d.w8(r, c.camouflage_tile);
        d.w8(static_cast<u16>(r + 1), c.saved_tile);
        d.w8(static_cast<u16>(r + 2), c.timer_flags);
        d.w16(static_cast<u16>(r + 3), c.cell);
    }
    for (unsigned i = 0; i < b.tile_solid_props.size(); ++i) d.w8(static_cast<u16>(0x8E1D + i), b.tile_solid_props[i]);
    for (unsigned i = 0; i < b.pickups.size(); ++i) {
        const assets::Pickup& e = b.pickups[i];
        const u16 r = static_cast<u16>(kEffectSources + 7 * i);
        d.w16(r, e.x);
        d.w16(static_cast<u16>(r + 2), e.y);
        d.w16(static_cast<u16>(r + 4), e.frame);
        d.w8(static_cast<u16>(r + 6), e.sway);
    }
    for (unsigned i = 0; i < b.platforms.size(); ++i) {
        const assets::Platform& t = b.platforms[i];
        const u16 r = static_cast<u16>(kTerrain + 0x0F * i);
        d.w16(r, t.x);
        d.w16(static_cast<u16>(r + 2), t.y);
        d.w16(static_cast<u16>(r + 4), t.sprite);
        d.w8(static_cast<u16>(r + 6), t.flags);
        if (const auto* f = std::get_if<assets::FallingPlatform>(&t.motion)) {
            d.w8(static_cast<u16>(r + 7), f->fall_speed);
            d.w8(static_cast<u16>(r + 9), f->reload);
            d.w8(static_cast<u16>(r + 0x0A), f->state);
            d.w16(static_cast<u16>(r + 0x0B), f->displacement);
            d.w8(static_cast<u16>(r + 0x0D), f->delay);
        } else if (const auto* m = std::get_if<assets::MovingPlatform>(&t.motion)) {
            d.w16(static_cast<u16>(r + 7), m->target);
            d.w16(static_cast<u16>(r + 0x0A), m->period);
            d.w16(static_cast<u16>(r + 0x0C), m->counter);
            d.w8(static_cast<u16>(r + 0x0E), m->cur_speed);
        }
    }
    d.w16(0x91F7, b.boss.boss_min_x);
    d.w16(0x91F9, b.boss.boss_max_x);
    d.w8(0x91FB, b.boss.boss_level_factor);
    d.w16(0x91FC, b.boss.boss_energy);
    d.w8(0x91FE, b.boss.boss_state);
    d.w16(0x91FF, b.boss.boss_x);
    d.w16(0x9201, b.boss.boss_y);
}

struct HistoryField {
    const char* name;
    u16 TraceHistory::*value;
    int width;
};

constexpr HistoryField kHistoryFields[] = {
    {"LastSpawnedChild", &TraceHistory::last_spawned_child, 2},
    {"LandingFlag", &TraceHistory::landing_flag, 1},
    {"LandingDepth", &TraceHistory::landing_depth, 1},
    {"EffectOriginX", &TraceHistory::effect_origin_x, 2},
    {"EffectOriginY", &TraceHistory::effect_origin_y, 2},
    {"EffectFrame", &TraceHistory::effect_frame, 2},
    {"ScriptFrameFlags", &TraceHistory::script_frame_flags, 1},
    {"VerticalInputHeld", &TraceHistory::vertical_input_held, 1},
    {"UnusedCountdown", &TraceHistory::unused_countdown, 1},
    {"StateFrameCounter", &TraceHistory::state_frame_counter, 2},
    {"BonusCompleteFlag", &TraceHistory::bonus_complete, 1},
};

u32 replace_low_bytes(u32 saved, u32 value, int width) {
    for (int k = 0; k < width; ++k)
        saved = (saved & ~(0xFFu << (8 * k))) | (((value >> (8 * k)) & 0xFF) << (8 * k));
    return saved;
}

}  // namespace

void TraceHistory::observe(const RuleObservation& event, const GameState& state) {
    std::visit([&](const auto& observed) {
        using Event = std::decay_t<decltype(observed)>;
        if constexpr (std::is_same_v<Event, LifeReset>) {
            vertical_input_held = unused_countdown = state_frame_counter = bonus_complete = 0;
        } else if constexpr (std::is_same_v<Event, PlayerActionSelected>) {
            vertical_input_held = state.input.held_byte(state.input.input_up || state.input.input_down);
            state_frame_counter = observed.changed ? 1 : sat_inc16(state_frame_counter);
            unused_countdown = sat_dec8(static_cast<u8>(unused_countdown));
        } else if constexpr (std::is_same_v<Event, BonusCompleted>) {
            bonus_complete = 1;
        } else if constexpr (std::is_same_v<Event, CreatureSlotReserved>) {
            last_spawned_child = slot_addr(kSlotCreature0 + observed.index);
        } else if constexpr (std::is_same_v<Event, CreatureScriptStepped>) {
            script_frame_flags = observed.events;
        } else if constexpr (std::is_same_v<Event, HitboxTested>) {
            landing_flag = observed.landing;
            if (observed.landing) landing_depth = observed.depth;
        } else if constexpr (std::is_same_v<Event, ParticleOriginSelected>) {
            effect_origin_x = observed.x;
            effect_origin_y = observed.y;
        } else if constexpr (std::is_same_v<Event, ParticleFrameSelected>) {
            effect_frame = observed.frame;
        }
    }, event);
}

void build_ds_image(const GameState& s, const assets::LevelAssets* level, const TraceHistory& history, DsImage& d) {
    d.b.fill(0);
    put_level_block(s, level, d);
    for (const Scalar& sc : kScalars) {
        const u16 off = label_off(sc.name);
        const u32 v = sc.get(s);
        if (sc.width == 1) d.w8(off, static_cast<u8>(v));
        else d.w16(off, static_cast<u16>(v));
    }
    for (const HistoryField& field : kHistoryFields) {
        const u16 off = label_off(field.name);
        const u16 value = history.*field.value;
        if (field.width == 1) d.w8(off, static_cast<u8>(value));
        else d.w16(off, value);
    }
    put_slots(s, history, d);
    const u16 tally = label_off("ItemTallyCounts");
    for (unsigned i = 0; i < kItemTallyCount; ++i) d.w8(static_cast<u16>(tally + i), s.game.item_tally_counts[i]);
    const u16 flakes = label_off("FlakeTable");
    for (unsigned i = 0; i < kFlakeCount; ++i) d.w16(static_cast<u16>(flakes + 2 * i), s.life.flake_table[i]);
    for (unsigned i = 0; i < kFlyCount; ++i) {
        const Fly& f = s.life.flies[i];
        const u16 r = static_cast<u16>(kFlies + 8 * i);
        d.w16(r, f.x);
        d.w16(static_cast<u16>(r + 2), f.y);
        d.w8(static_cast<u16>(r + 4), f.vel_x);
        d.w8(static_cast<u16>(r + 5), f.vel_y);
        d.w8(static_cast<u16>(r + 6), f.timer);
        d.w8(static_cast<u16>(r + 7), f.flee);
    }
    const u16 l5p = label_off("L5Projectile");
    for (unsigned i = 0; i < kTreeLeafCount; ++i) {
        const TreeLeaf& p = s.life.tree_leaves[i];
        const u16 r = static_cast<u16>(l5p + 0x0B * i);
        d.w16(r, p.x);
        d.w16(static_cast<u16>(r + 2), p.y);
        d.w16(static_cast<u16>(r + 4), p.frame);
        d.w16(static_cast<u16>(r + 6), p.vel_y);
        d.w16(static_cast<u16>(r + 8), p.drift);
        d.w8(static_cast<u16>(r + 0x0A), p.drift_step);
    }
    const u16 dots = label_off("DebrisRecord");
    for (unsigned i = 0; i < kRopeDotCount; ++i) {
        const RopeDot& c = s.life.rope_dots[i];
        const u16 r = static_cast<u16>(dots + 6 * i);
        d.w16(r, c.x);
        d.w16(static_cast<u16>(r + 2), c.y);
        d.w8(static_cast<u16>(r + 4), c.angle);
        d.w8(static_cast<u16>(r + 5), c.distance);
    }
}

int poke_label(GameState& s, TraceHistory& history, const std::string& label, u32 value, int width) {
    const Label* l = find_label(label);
    const int w = width ? width : (l && l->width ? l->width : 1);
    for (const HistoryField& field : kHistoryFields) {
        if (label != field.name) continue;
        if (field.value == &TraceHistory::last_spawned_child)
            throw std::runtime_error("poke: the tool cannot write label " + label);
        if (w > field.width) throw std::runtime_error("poke: " + label + " wider than its field");
        u16& saved = history.*field.value;
        saved = static_cast<u16>(replace_low_bytes(saved, value, w));
        if (field.value == &TraceHistory::bonus_complete) saved = saved != 0;
        return w;
    }
    const Scalar* sc = find_scalar(label);
    if (!sc || !sc->set) throw std::runtime_error("poke: the tool cannot write label " + label);
    if (w > sc->width) throw std::runtime_error("poke: " + label + " wider than its field");
    sc->set(s, replace_low_bytes(sc->get(s), value, w));
    return w;
}

}  // namespace pre2::headless
