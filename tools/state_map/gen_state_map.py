"""Generate docs/STATE_MAP.md from c/pre2_sym.h of the reconstruction (PRE2_RECON_DIR), the
"All DATA labels" table of docs/TABLE_MAP.md and state_map_body.md (this directory).
Usage: PRE2_RECON_DIR=<recon checkout> python tools/state_map/gen_state_map.py"""
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
RECON = os.environ.get('PRE2_RECON_DIR')
if not RECON:
    raise SystemExit('set PRE2_RECON_DIR to the pre2_recon checkout')

syms = []
for l in open(os.path.join(RECON, 'c', 'pre2_sym.h')):
    m = re.match(r'#define DS_(\w+) 0x([0-9A-F]+)u', l)
    if m:
        syms.append((m.group(1), int(m.group(2), 16)))
syms.sort(key=lambda s: s[1])

# class and disposition from TABLE_MAP "All DATA labels"
tm = {}
in_all = False
for l in open(os.path.join(ROOT, 'docs', 'TABLE_MAP.md'), encoding='utf-8'):
    if l.startswith('## All DATA labels'):
        in_all = True
        continue
    if in_all and l.startswith('## '):
        break
    if in_all and l.startswith('| ') and not l.startswith('| Label'):
        c = [x.strip() for x in l.strip().strip('|').split('|')]
        if len(c) >= 5:
            tm[c[0]] = (c[3], c[4])

S = 's.'  # GameState
M = {}    # label -> (expr, type, notes)


def st(label, expr, typ, notes=''):
    M[label] = (expr, typ, notes)


def ns(label, reason):
    M[label] = ('not state', '', reason)


def own(label, owner, reason=''):
    M[label] = ('owned by ' + owner, '', reason)


# session configuration and segments
st('ClockYear', 'cfg.clock_year', 'u16', 'GameConfig input (RTC); reference 1994, image 07BCh')
for n in ['SceneHeapBase', 'ForegroundTileSegment', 'NextFreeSegment', 'ExpandDstSegment', 'ExpandSrcSegment',
          'SpriteDataSegment', 'LevelSegment', 'TileSheetSegment', 'PictureSegment']:
    ns(n, 'segment of a loaded resource; the asset store owns the data')
ns('FontSheetSegment', 'segment (KEYB.SQZ load quirk: the heap mark is reset to it; no state effect)')
# input log
st('InputLog', S + 'input_log.entries[i].value', 'u8', 'entry i at 003F + 2i; entries[1022] holds the 55AAh end word')
st('InputLogCounts', S + 'input_log.entries[i].count', 'u8', 'held for count + 1 polls')
st('DemoExpertFlag', S + 'input_log.demo_expert_flag', 'u8', '')
st('DemoStartLevel', S + 'input_log.demo_start_level', 'u8', '')
st('DemoPlayback', S + 'input_log.demo_playback', 'u8', '')
st('InputLogCursor', S + 'input_log.input_log_cursor', 'u16', 'byte offset = 2 x entry index; recording stops at 7FCh')
st('DemoInputValue', S + 'input_log.demo_input_value', 'u8', '')
st('DemoRepeatCount', S + 'input_log.demo_repeat_count', 'u8', '')
# lives
st('Energy', S + 'per_life.health.hearts', 'u8', 'kFullHearts (3) after ResetLevelState; word gap, byte accesses only')
st('Lives', S + 'game.lives', 'u8', 'new game 2')
for n, _, _ in [('JoystickInhibit', 'joystick_inhibit', 'u8'), ('JoystickTimeout', 'joystick_timeout', 'u16'),
                ('JoyLeftLimit', 'joy_left_limit', 'u16'), ('JoyUpLimit', 'joy_up_limit', 'u16'),
                ('JoyDownLimit', 'joy_down_limit', 'u16'), ('JoyRightLimit', 'joy_right_limit', 'u16'),
                ('JoystickShift', 'joystick_shift', 'u8'), ('JoyCalibrateTries', 'joy_calibrate_tries', 'u8'),
                ('JoyShiftA', 'joy_shift_a', 'u8'), ('JoyShiftB', 'joy_shift_b', 'u8')]:
    ns(n, 'the reference machine has no joystick: CalibrateJoystick selects none, ReadJoystickTimes returns at once (game/input.cpp)')
for n, f in [('InputFire', 'input_fire'), ('InputLook', 'input_look'), ('InputUp', 'input_up'),
             ('InputDown', 'input_down'), ('InputRight', 'input_right'), ('InputLeft', 'input_left')]:
    st(n, S + 'input.' + f, 'bool', 'the trace prints InputState::held_byte: FFh from the keyboard, 01h from a demo')
st('LastFrameTick', S + 'clocks.last_frame_tick', 'u16', '')
st('SlowTickCount', S + 'clocks.slow_tick_count', 'u16', '')
st('SlowTickCountHigh', S + 'clocks.slow_tick_count_high', 'u16', '')
st('KeyDownTable', S + 'input.key_down_table', 'u8[128]', 'index = scan code')
for n, o in syms:
    if n.startswith('KeyDown') and n != 'KeyDownTable':
        st(n, S + 'input.key_down_table[0x%02X]' % (o - 0x27F4), 'u8', '')
st('LastScanCode', S + 'input.last_scan_code', 'u8', '')
st('RandomSeed', S + 'rng.random_seed', 'u16', 'image 1234h')
st('SecretCellTotal', S + 'level.secret_cell_total', 'u16', '')
st('SecretCellsRevealed', S + 'level.secret_cells_revealed', 'u16', '')
st('LevelItemTotal', S + 'level.level_item_total', 'u16', '')
st('LevelItemsCollected', S + 'level.level_items_collected', 'u16', '')
st('WindRandA', S + 'rng.wind_rand_a', 'u8', 'image 05h; LevelStart re-seeds')
st('WindRandB', S + 'rng.wind_rand_b', 'u8', 'image 22h')
st('WindRandC', S + 'rng.wind_rand_c', 'u8', 'image 86h')
st('WindRandWord', S + 'rng.wind_rand_word', 'u16', 'image E58Dh')
st('MapRows', S + 'level.map_rows', 'u8', '')
st('CurrentLevel', S + 'game.current_level', 'u8', '')
own('LevelFileChar', 'runtime/loader', 'file-name character, derived from CurrentLevel')
own('BackFileChar', 'runtime/loader', 'file-name character, derived from CurrentLevel')
own('RingTileOffset', 'PresentState', 'VRAM tile-ring bookkeeping')
st('ScriptPointer', S + 'life.wind.entry', 'WindScriptRef', 'see Pointer-valued fields')
st('ScriptFrameCounter', S + 'life.wind.frames', 'u16', '')
for n, o in syms:
    if n.startswith('Iris'):
        own(n, 'PlayFlowState', 'iris close workspace')
st('PrevCameraCol', S + 'tile_view.prev_camera_col', 'u16', 'redraw bookkeeping (55AAh = full redraw)')
st('PrevCameraRow', S + 'tile_view.prev_camera_row', 'u16', 'redraw bookkeeping')
st('CameraCol', S + 'camera.camera_col', 'u16', 'byte reads = low byte')
st('CameraRow', S + 'camera.camera_row', 'u16', 'byte reads = low byte')
own('ColumnRing', 'PresentState', 'VRAM column ring')
own('RowRing', 'PresentState', 'VRAM row ring')
ns('SpriteRelY', 'DrawSpriteObjects local')
ns('CurrentObject', 'DrawSpriteObjects local (slot being drawn)')
st('VisibleTileFlags', S + 'tile_view.visible_tile_flags', 'u8', 'overlay redraw flags; gates foreground work')
ns('MixedTileCount', 'ClassifyTileCache writes it; never read')
st('GridDirtyFlag', S + 'tile_view.overlay_tiles_in_view', 'u8', 'read by the camera step choice')
st('ScrollAnimCounter', S + 'tile_view.scroll_anim_counter', 'u8', 'scroll redraw counter')
own('BackdropCursor', 'PresentState', 'backdrop restore pointer')
st('TileClassTable', S + 'level.tile_class_table', 'u8[256]', 'read by player.c (head bump)')
# render slots
st('RenderSlots', S + 'slots.overlay.x', 'i16', 'slot 0 +0; table base: slots.header(i)')
st('PlayerRenderY', S + 'slots.overlay.y', 'i16', 'slot 0 +2')
st('PlayerSprite', S + 'slots.overlay.frame', 'u16', 'slot 0 +4')
st('PlayerOverlayBlink', S + 'slots.overlay.blink', 'u8', 'slot 0 +11h')
st('PlayerX', S + 'slots.player.x', 'i16', 'slot 1')
st('PlayerY', S + 'slots.player.y', 'i16', '')
st('PlayerFrameWord', S + 'slots.player.frame', 'u16', '')
st('PlayerFrameHigh', S + 'slots.player.frame', 'u16', 'high byte of the frame word: drawn(), flashing(), mirrored()')
st('PlayerVelX', S + 'slots.player.vel_x', 'i16', '')
st('PlayerVelXHigh', 'high byte of `' + S + 'slots.player.vel_x`', 'u8', '')
st('MotionShift', S + 'slots.player.motion_shift', 'u8', '')
st('PlayerFacing', S + 'slots.player.facing', 'i16', '+1 right, -1 left; 0 before the first choice of a life')
st('CurrentAnimId', S + 'slots.player.current_anim_id', 'AnimKey', 'a state, an animation id or a speed (AnimKey::speed)')
st('PlayerAnimPtr', S + 'slots.player.anim_cursor', 'PlayerAnimRef', 'see Pointer-valued fields')
st('PlayerVelY', S + 'slots.player.vel_y', 'i16', '')
st('PlayerVelYHigh', 'high byte of `' + S + 'slots.player.vel_y`', 'u8', '')
st('SubAnimKey', S + 'slots.player.sub_anim_key', 'PlayerAnim', '')
st('PlayerHurtTimer', S + 'slots.player.blink', 'u8', 'slot 1 +11h')
st('RenderSlot2X', S + 'slots.projectiles[0].x', 'i16', 'slot 2 header (intro scene and gameplay)')
st('RenderSlot2Y', S + 'slots.projectiles[0].y', 'i16', '')
st('RenderSlot2Frame', S + 'slots.projectiles[0].frame', 'u16', '')
st('RenderSlot2Owner', S + 'screens.intro[0].owner', 'u16', 'X: intro scene body (Render slot aliasing)')
st('RenderSlot2Facing', S + 'screens.intro[0].faces_left', 'bool', 'X; the word 0 or -1 (true)')
st('RenderSlot2Script', S + 'screens.intro[0].script', 'CreatureScriptRef', 'X; kIntroSceneCreatureScript')
st('RenderSlot2State', S + 'screens.intro[0].hop_vel', 'u16', 'X; +0Eh hop velocity')
st('RenderSlot3X', S + 'slots.projectiles[1].x', 'i16', 'slot 3')
st('RenderSlot3Y', S + 'slots.projectiles[1].y', 'i16', '')
st('RenderSlot3Frame', S + 'slots.projectiles[1].frame', 'u16', '')
st('RenderSlot4X', S + 'slots.projectiles[2].x', 'i16', 'slot 4')
st('RenderSlot4Y', S + 'slots.projectiles[2].y', 'i16', '')
st('RenderSlot4Frame', S + 'slots.projectiles[2].frame', 'u16', '')
st('GameOverAnimFrame', S + 'slots.creatures[10].frame', 'u16', 'X use of slot 21 +4 (game-over decor)')
for k in range(5):
    sl = 103 + k
    st('BossSlot%dX' % sl, S + 'slots.boss_parts[%d].x' % k, 'i16', '')
    st('BossSlot%dY' % sl, S + 'slots.boss_parts[%d].y' % k, 'i16', '')
    st('BossSlot%dFrame' % sl, S + 'slots.boss_parts[%d].frame' % k, 'u16', '')
    st('BossSlot%dFlags' % sl, S + 'slots.boss_parts[%d].frame' % k, 'u16', 'high byte of the frame word: drawn(), flashing(), mirrored()')
ns('FrameDataOffsets', 'sprite-sheet layout; the asset store owns it')
ns('FrameDataSegments', 'sprite-sheet layout; the asset store owns it')
for t in range(3):
    st('AnimPhase%dTable' % t, S + 'level.anim_phase_tables[%d]' % t, 'u8[256]', 'built by BuildAnimatedTileTables')
    st('AnimPhase%dAt1' % t, S + 'level.anim_phase_tables[%d][1]' % t, 'u8', '')
    st('AnimPhase%dAt2' % t, S + 'level.anim_phase_tables[%d][2]' % t, 'u8', '')
st('AnimTileFlags', S + 'level.anim_tile_flags', 'u8[256]', 'also the wrap mark of AnimRemapPtr')
st('AnimTileFlagsTail', S + 'level.anim_tile_flags[1..255]', 'u8', '')
st('BridgeDipTile', S + 'session.bridge_dip_cell', 'u16', 'the dipped cell (not a tile); image 55AAh = kNoBridgeDip')
st('CheckpointX', S + 'level.checkpoint_x', 'i16', '')
st('CheckpointY', S + 'level.checkpoint_y', 'i16', '')
ns('CeilingPushPtr', 'never written (0); the head-bump push branch reads a record at ds:0000 '
   '(constant bytes of the image, no-op with shipped data): the translator uses those constants')
st('AnimVisibleFlag', S + 'tile_view.animated_tiles_in_view', 'u8', '')
st('PopupRingHead', S + 'life.dust_head', 'u8', 'dust slot index 0..4; see Pointer-valued fields')
ns('WanderStepX', 'scratch of UpdateFireflies / UpdateWanderingChild, written before read (game-state.md 6)')
ns('WanderStepY', 'as WanderStepX')
st('AnimRemapPtr', S + 'session.tile_anim_phase', 'AnimPhaseRef', 'see Pointer-valued fields')
# per-life block: PerLifeBlock's groups, and the gorilla's part (boss.fight), reset together
plb = [('FineScroll', 'follow.fine_scroll', 'u8'), ('PlayerAltModeFlag', 'player.has_glider', 'bool'),
       ('MomentumCounter', 'player.glider_lift', 'u8'), ('PlayerAirFlags', 'player.flight', 'u8'),
       ('StrokeCounter', 'player.glider_run_up', 'u8'), ('EnergyPieces', 'health.pieces', 'u8'),
       ('LastLandY', 'player.last_land_y', 'i16'), ('SpawnSideToggle', 'world.spawn_side_toggle', 'u8'),
       ('AttackRecoveryTimer', 'player.attack_recovery_timer', 'u8'), ('ChargeLevel', 'player.charge_level', 'u8'),
       ('FrameFlagsRaw', 'player.frame_flags_raw', 'u8'), ('AttackAnimLock', 'player.attack_anim_lock', 'u8'),
       ('JumpFrame', 'player.jump_frame', 'u8'), ('FallCounter', 'player.fall_counter', 'u8'),
       ('PlayerActionTicks', 'player.action_ticks', 'u8'), ('AnimTickCounter', 'clock.anim_tick_counter', 'u8'),
       ('SpritePassCounter', 'clock.sprite_pass_counter', 'u16'), ('ScrollFollowGate', 'follow.scroll_follow_gate', 'u8'),
       ('HorizontalInputHeld', 'player.horizontal_input_held', 'u8'), ('VerticalInputHeld', 'trace_only.vertical_input_held', 'u8'),
       ('JumpCooldown', 'player.jump_cooldown', 'u8'), ('LandingBlockTimer', 'player.landing_block_timer', 'u8'),
       ('EnemyTransformTimer', 'world.enemy_transform_timer', 'u16'), ('RespawnState', 'outcome.respawn.frames', 'u8'),
       ('EndSignal', 'outcome.game_end', 'GameEnd'), ('LevelEndMode', 'outcome.level_end', 'LevelEnd'),
       ('FrameKeptPace', 'clock.frame_kept_pace', 'u8'), ('UnusedCountdown', 'trace_only.unused_countdown', 'u8'),
       ('ShakeMagnitude', 'shake.magnitude', 'u8'), ('StateFrameCounter', 'trace_only.state_frame_counter', 'u16'),
       ('HScrollDir', 'follow.h_scroll_dir', 'FollowDir'), ('VScrollActive', 'follow.v_scroll_active', 'u8'),
       ('VScrollTargetRow', 'follow.v_scroll_target_row', 'i16'), ('AirborneFlag', 'player.ground_contact', 'GroundContact'),
       ('SnowWind', 'world.snow_wind', 'u16'), ('ShakeRows', 'shake.rows', 'i16'),
       ('PlatformDeltaX', 'player.platform_delta_x', 'i16'), ('PlatformDeltaY', 'player.platform_delta_y', 'i16'),
       ('PlayerOnPlatform', 'player.on_platform', 'bool'), ('BonusCompleteFlag', 'trace_only.bonus_complete', 'bool'),
       ('BonusFlashTimer', 'bonus.flash_timer', 'u8'), ('FadeOutActive', 'lights.fade', 'LightFade'),
       ('FadeInActive', 'lights.fade', 'LightFade'), ('PaletteFadeStep', 'lights.fade_step', 'u8'),
       ('LightsOffFlag', 'lights.off', 'bool'), ('BossCounter', '@boss.fight.aggression', 'u8'),
       ('BossVelX', '@boss.fight.vel_x', 'i16'), ('BossVelY', '@boss.fight.vel_y', 'i16'),
       ('BossAnimLatch', '@boss.fight.anim_latch', 'BossAnimRef')]
for lab, f, t in plb:
    note = 'per-life block'
    if lab in ('SpritePassCounter', 'EnemyTransformTimer', 'ShakeRows'):
        note += '; byte reads = low byte'
    if lab == 'BossAnimLatch':
        note += '; 0000h -> kNoBossAnim'
    if lab == 'UnusedCountdown':
        note += '; written, never read'
    if t == 'bool':
        note += '; the game writes 0 and 1 only'
    if lab == 'RespawnState':
        note += '; in a RespawnCountdown'
    if lab == 'HorizontalInputHeld':
        note += '; InputState::held_byte (FFh or 01h)'
    if lab == 'FadeOutActive':
        note = 'set during LightFade::Darken'
    if lab == 'FadeInActive':
        note = 'set during LightFade::Brighten'
    st(lab, S + (f[1:] if f.startswith('@') else 'per_life.' + f), t, note)
st('ExtraLifeBlocks', S + 'game.extra_life_blocks', 'u16', '')
st('ScoreLow', S + 'game.score', 'u32', 'low word')
st('ScoreHigh', S + 'game.score', 'u32', 'high word')
st('ItemTallyCounts', S + 'game.item_tally_counts', 'u8[71h]', 'also holds the respawn snapshot in the original (Aliasing)')
st('ItemTotal', S + 'game.item_total', 'u16', '')
for n in ['HudCacheScoreLow', 'HudCacheScoreHigh', 'HudCacheLives', 'HudCacheEnergy', 'HudCacheBonus']:
    own(n, 'PresentState', 'last drawn HUD value')
st('BonusLetterMask', S + 'game.bonus_letter_mask', 'u8', '')
st('SpecialItemMask', S + 'game.special_item_mask', 'u8', '')
st('FlakeTable', S + 'life.flake_table', 'u16[256]', 'flies follow at 6EA9h: life.flies')
ns('DecimalDigitBuffer', 'number-to-text scratch of the HUD/tally printer')
st('VScrollDirtyStepPtr', S + 'session.vscroll_step_table', 'VScrollStepRef', 'see Pointer-valued fields')
st('PlayerWeaponType', S + 'game.player_weapon_type', 'u8', 'image 3, new game 0')
st('PlayerAttackPower', S + 'game.player_attack_power', 'u8', 'image 0, new game 14h')
st('AltMomentumStep', S + 'session.glider_pitch', 'u8', 'image 3')
st('L5Projectile', S + 'life.tree_leaves', 'L5Projectile[5]', 'FFh fill on reset')
st('DebrisRecord', S + 'life.rope_dots', 'RopeDot[20]', 'FFh fill on reset; overflow: Aliasing')
st('SideTileClassTable', S + 'level.tables.side_tile_class_table', 'u8[256]', 'L')
st('GroundTypeTable', S + 'level.tables.ground_type_table', 'u8[256]', 'L')
st('TileFlagsTable', S + 'level.tables.tile_flags_table', 'u8[256]', 'L')
for lab, f, t in [('CameraBandTopRow', 'camera_band_top_row', 'u16'), ('LevelStartX', 'level_start_x', 'i16'),
                  ('LevelStartY', 'level_start_y', 'i16'), ('CameraRightLimitCol', 'camera_right_limit_col', 'u16'),
                  ('LevelFlags', 'level_flags', 'assets::LevelFlags')]:
    st(lab, S + 'live.header.' + f, t, 'F: restored from level.block_template')
st('TileForegroundGraphic', S + 'live.tile_foreground_graphic', 'u16[256]', '')
st('SpriteBankA', S + 'live.sprite_banks.sprite_bank_a', 'u16', 'image 0035h')
st('SpriteBankB', S + 'live.sprite_banks.sprite_bank_b', 'u16', 'image 0138h')
st('TileSolidProps', S + 'live.tile_solid_props', 'u8[256]', 's8 per tile')
for lab, f, t in [('BossMinX', 'boss_min_x', 'i16'), ('BossMaxX', 'boss_max_x', 'i16'),
                  ('BossLevelFactor', 'boss_level_factor', 'u8'), ('BossEnergy', 'boss_energy', 'i16'),
                  ('BossState', 'boss_state', 'u8'), ('BossX', 'boss_x', 'i16'), ('BossY', 'boss_y', 'i16')]:
    st(lab, S + 'live.boss.' + f, t, 'F (template)')
st('LevelTemplate', S + 'level.block_template', 'assets::LevelBlock', 'copy of 815Eh..9202h')
st('CellChangeMarks', S + 'respawn.cell_live', 'u8[80]',
   'two uses: the respawn snapshot here, the flood-fill marks a local of open_connected_secrets (Aliasing)')
ns('WanderDistSqLow', 'UpdateWanderingChild local (written before read)')
ns('WanderDistSqHigh', 'UpdateWanderingChild local')
ns('FollowerOverlapMode', 'the Reach argument of test_hitbox_overlap; 0 at every observation (the trace prints 0)')
for lab, f, t in [('Level5HitRecoil', 'tree_hit_recoil', 'u8'), ('Level5HitsLeft', 'tree_hits_left', 'u8'),
                  ('Level5Phase', 'tree_phase', 'TreePhase'), ('Level5PartCFrame', 'tree_foliage_frame', 'u8'),
                  ('Level5PartBPose', 'tree_branch_b_pose', 'u8'), ('Level5PartAPose', 'tree_branch_a_pose', 'u8'),
                  ('Level5StepTimer', 'tree_step_timer', 'u8'), ('Level5StepsLeft', 'tree_steps_left', 'u8')]:
    st(lab, S + 'level5.' + f, t, 'L5')
st('LastSpawnedChild', S + 'scratch.last_spawned_child', 'u8', 'child index; see Pointer-valued fields; trace only (the spawners return the creature)')
st('LandingFlag', S + 'scratch.landing_flag', 'u8', 'trace only (test_hitbox_overlap returns Overlap)')
st('LandingDepth', S + 'scratch.landing_depth', 'u8', 'trace only (test_hitbox_overlap returns Overlap)')
st('BiosSeed', 'cfg.password_seed', 'u16', 'GameConfig, reference 0020h (unresolved.md M1)')
ns('BiosSeedReady', 'cache flag of the BIOS hash; the seed is the GameConfig constant')
st('EffectOriginX', S + 'scratch.effect_origin_x', 'i16', 'trace only (spawn_effect_burst takes a Burst)')
st('EffectOriginY', S + 'scratch.effect_origin_y', 'i16', 'trace only (spawn_effect_burst takes a Burst)')
st('EffectFrame', S + 'scratch.effect_frame', 'u16', 'trace only (Burst; the taken pickup\'s word)')
st('LastEffectTick', S + 'session.last_effect_tick', 'u16', 'never reset')
st('LastDebrisSlot', S + 'scratch.last_popup_slot', 'u8', 'popup index; see Pointer-valued fields')
st('ScriptFrameFlags', S + 'scratch.script_frame_flags', 'u8', 'F*; trace only (run_creature_handler takes the events)')
st('PlayerBoxSpawnIndex', S + 'level.player_box_spawn_index', 'u8', 'entry 0..7 (= byte offset / 2)')
st('BossStateTimer', S + 'boss.boss_state_timer', 'u16', 'L*')
st('BossOpByte', S + 'boss.boss_op_byte', 'u8', 'L*')
st('BossMirrored', S + 'boss.boss_mirrored', 'bool', 'L*')
st('BossDistX', S + 'boss.boss_dist_x', 'u16', 'L*')
st('BossHitTick', S + 'boss.boss_hit_tick', 'u16', 'L*')
st('BossAnimCursor', S + 'boss.boss_anim_cursor', 'BossAnimRef', 'image A427h = kBossAnimDormant')
st('BossAnimPtr', S + 'boss.boss_anim_request', 'BossAnimRef', 'image 0000h = kNoBossAnim')
for k in range(5):
    st('BossPart%dX' % k, S + 'boss.boss_pose[%d].x' % k, 'i16', 'L*')
    st('BossPart%dY' % k, S + 'boss.boss_pose[%d].y' % k, 'i16', '')
    st('BossPart%dFrame' % k, S + 'boss.boss_pose[%d].frame' % k, 'u16', '')
    st('BossPart%dFrameHi' % k, S + 'boss.boss_pose[%d].frame_high()' % k, 'u8', '')
for lab, f in [('BossStrikePartSlot', 'boss_strike_arm_slot'), ('BossGuardPartSlot', 'boss_guard_arm_slot'),
               ('BossWeakPartSlot', 'boss_head_slot')]:
    st(lab, S + 'boss.' + f, 'u8', 'render slot number; see Pointer-valued fields')
st('Level9ScheduleCursor', S + 'level9.level9_schedule_cursor', 'Level9ScheduleRef', 'F*')
st('Level9RepeatsLeft', S + 'level9.level9_repeats_left', 'u8', 'F*')
st('Level9HitCycle', S + 'level9.level9_hit_cycle', 'u8', 'F*')
st('Level9ScriptPtr', S + 'level9.level9_script', 'Level9ScriptRef', 'F*')
st('Level9BossEnergy', S + 'level9.level9_boss_energy', 'u16', 'byte decrement of the low byte')
own('ExpertFlag', 'FrontendState', 'menu choice; copied into ExpertMode and DemoExpertFlag')
st('ExpertMode', S + 'game.expert_mode', 'u8', '')
for n in ['PrevMapScrollX', 'PrevMapScrollY', 'MapScrollX', 'MapScrollY', 'ScreenStartOffset',
          'PrevScreenStartOffset', 'WavePhase', 'TextCursorOffset', 'CodeInputCount', 'CodeEntryState',
          'TextAdvance', 'TextFontBank', 'FrameCallback', 'CodeErrorTimer', 'ScreenExitRequested',
          'CodeHistory0', 'CodeHistory1', 'CodeHistory2', 'CodeValue', 'ScreenFirstFrame']:
    own(n, 'FrontendState', 'world map / code entry screens')

st('ResourceFlags', S + 'audio.resource_flags', 'u8[18]', 'bit 01h active music slot, 08h pinned; 02h/04h (cache location) ignored')
rows = []
missing = []
for n, o in syms:
    cls, disp = tm.get(n, ('?', ''))
    if n in M:
        expr, typ, notes = M[n]
    elif disp.startswith('emitted') or disp.startswith('derived'):
        expr, typ, notes = 'table -> see TABLE_MAP', '', disp
    elif disp.startswith('platform'):
        expr, typ, notes = 'not state', '', disp
    else:
        missing.append(n)
        continue
    if expr.startswith('s.') or expr.startswith('cfg.'):
        expr = '`' + expr + '`'
    if typ:
        typ = '`' + typ + '`'
    rows.append('| %s | %04X | %s | %s | %s | %s |' % (n, o, cls, expr, typ, notes.replace('|', '/')))
if missing:
    raise SystemExit('unmapped: ' + ' '.join(missing))

body = open(os.path.join(HERE, 'state_map_body.md'), encoding='utf-8').read()
head, tail = body.split('<!-- LABELS -->')
out = head + '| Label | ds | Class | C++ expression | Type | Notes |\n|---|---|---|---|---|---|\n' + '\n'.join(rows) + '\n' + tail
open(os.path.join(ROOT, 'docs', 'STATE_MAP.md'), 'w', encoding='utf-8', newline='\n').write(out)
print('rows', len(rows))
