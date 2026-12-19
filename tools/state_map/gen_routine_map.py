"""Generate docs/ROUTINE_MAP.md: every routine of the reconstruction's c/*.c with its native owner
and whether it waits. Usage: PRE2_RECON_DIR=<recon checkout> python tools/state_map/gen_routine_map.py

Owner assignment: DECLARED (the module-header declarations) first, then OVERRIDE, then the file
default (FILE_OWNER). Blocking: transitive call closure over the recon C to the wait primitives
(WAITS)."""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
RECON = os.environ.get('PRE2_RECON_DIR')
if not RECON:
    raise SystemExit('set PRE2_RECON_DIR to the pre2_recon checkout')
CDIR = os.path.join(RECON, 'c')

# ---- plumbing files: listed once (routines named in KEEP are mapped individually) -----------------
PLUMBING = {
    'audio_events.c': 'recon audio-event recorder for the oracle (AudioCommand is emitted by sound.hpp)',
    'dos_files.c': 'DOS file I/O (assets are preloaded: Sim::level_assets / game_assets)',
    'memory.c': 'DOS memory blocks and segments',
    'platform.c': 'recon host loop (poll, tick wait, frame hand-off)',
    'platform_dos.c': 'recon DOS host shim',
    'ports.c': 'I/O port emulation',
    'pools.c': 'recon pool-widening extension (pre2_pool_*), not original behaviour',
    'scene.c': 'recon scene recorder (native: game/scene.hpp)',
    'sqz.c': 'SQZ decompression (asset pipeline)',
    'vga.c': 'VGA register / VRAM emulation',
    'vga_bios.c': 'VGA BIOS calls',
    'view.c': 'recon view-variant extension (pre2_view), not original behaviour',
    'vram_store.c': 'VRAM backing store',
    'startup.c': 'program startup: memory, files, devices, CPU test (except the rows listed)',
    'interrupts.c': 'interrupt vectors, PIT, IRQ plumbing (except the rows listed)',
    'sound.c': 'tracker / Sound Blaster / AdLib / speaker output (except the rows listed)',
}
KEEP = {
    'ProbeCpuClass': 'GameConfig input: cfg.cpu_class',
    'InitSoundDevices': 'runtime play flow (device init)',
    'loc_07AD': 'input.hpp: timer_tick',
    'loc_17C0': 'input.hpp: timer_tick',
    'WaitSoundTicks': 'runtime play flow',
}

FILE_OWNER = {
    'player.c': 'private to player.hpp',
    'objects.c': 'private to objects.hpp',
    'effects.c': 'private to effects.hpp',
    'level.c': 'private to level.hpp',
    'render.c': 'private to present.hpp',
    'sprites.c': 'renderer only: no state effect',
    'system.c': 'machine: dropped',
    'screens.c': 'runtime frontend',
    'credits.c': 'runtime frontend',
    'game.c': 'runtime play flow',
}

# ---- declared in the module headers --------------------------------------------------------------
DECLARED = {
    # player.hpp
    'UpdatePlayer': 'player.hpp: update_player_begin + input.hpp: life_keys_end_frame + player.hpp: update_player_after_pause',
    'UpdatePlayerBody': 'player.hpp: update_player_begin + input.hpp: life_keys_end_frame + player.hpp: update_player_after_pause',
    'UpdatePlayerProjectiles': 'player.hpp: update_player_projectiles',
    'AdvancePlayerAnim': 'player.hpp: advance_player_anim',
    'ApplyPlayerFriction': 'player.hpp: apply_player_friction',
    'EmitPlayerTrailAt': 'player.hpp: emit_dust_at',
    'FinishPlayerLanding': 'player.hpp: finish_player_landing',
    'TriggerPlayerRespawnCore': 'player.hpp: kill_player',
    # objects.hpp
    'UpdateObjects': 'objects.hpp: update_objects',
    'SkipScriptToMarker': 'objects.hpp: start_death_animation',
    'DrainPlayerEnergy': 'objects.hpp: drain_player_energy',
    'SpawnDriftParticle': 'objects.hpp: spawn_drifting_rock',
    'SpawnFallingParticle': 'objects.hpp: spawn_falling_chandelier',
    # boss.hpp
    'UpdateBossFight': 'boss.hpp: update_boss_fight',
    'UpdateLevel5Sequence': 'boss.hpp: update_level5_sequence',
    'RunLevel9Script': 'boss.hpp: run_level9_script',
    # effects.hpp
    'UpdateFollowerSlots': 'effects.hpp: hit_with_weapons',
    'ProcessPlayerContacts': 'effects.hpp: process_player_contacts',
    'BuildEffectDrawList': 'effects.hpp: show_pickups_in_view',
    'UpdateBurstParticles': 'effects.hpp: update_burst_particles',
    'TickDebrisSlots': 'effects.hpp: tick_score_popups',
    'TestHitboxOverlap': 'effects.hpp: test_hitbox_overlap',
    'SpawnDebrisElement': 'effects.hpp: spawn_score_popup',
    'SpawnEffectBurst': 'effects.hpp: spawn_effect_burst',
    'SpawnFourDebrisParticles': 'effects.hpp: spawn_four_pickups',
    'ComputePasswordCode': 'effects.hpp: compute_password_code',
    # level.hpp
    'LoadLevel': 'level.hpp: load_level',
    'ResetLevelState': 'level.hpp: reset_level_state',
    'ResetRenderSlots': 'level.hpp: reset_render_slots',
    'UpdatePopupRing': 'level.hpp: update_dust',
    'UpdateTerrainEntities': 'level.hpp: update_platforms',
    'UpdateProximityTriggers': 'level.hpp: update_proximity_triggers',
    'UpdateCameraFollow': 'level.hpp: update_camera_follow',
    'UpdateCameraFixedStep': 'level.hpp: update_camera_fixed_step',
    'UpdateCameraShake': 'level.hpp: update_camera_shake',
    'ApplyCollectionRewards': 'level.hpp: apply_collection_rewards',
    'IncrementPlayerLives': 'level.hpp: increment_player_lives',
    'TryCaveTrigger': 'level.hpp: try_cave_trigger_begin + try_cave_trigger_finish',
    # random.hpp
    'NextWindRandom': 'random.hpp: next_wind_random',
    'StepRandomSeed': 'random.hpp: step_random_seed',
    # present.hpp
    'AnimateTiles': 'present.hpp: animate_tiles',
    'RedrawOverlayTiles': 'present.hpp: redraw_overlay_tiles',
    'CopyRingWindowToPage': 'present.hpp: copy_ring_window_to_page',
    'UpdateEffectParticles': 'present.hpp: plot_rope_dots',
    'DrawSpriteObjects': 'present.hpp: draw_sprite_objects',
    'DrawForegroundOverSprites': 'present.hpp: draw_foreground_over_sprites',
    'UpdateFireflies': 'present.hpp: update_flies',
    'UpdateWindAndFlakes': 'wind.hpp: step_wind, then present.hpp: update_snow',
    'UpdateHud': 'present.hpp: update_hud (head: level.hpp award_extra_lives)',
    'StepPaletteFade': 'present.hpp: step_palette_fade',
    'ScrollViewUp': 'present.hpp: scroll_view_up',
    'ScrollViewDown': 'present.hpp: scroll_view_down',
    'ScrollViewLeft': 'present.hpp: scroll_view_left',
    'ScrollViewRight': 'present.hpp: scroll_view_right',
    'RedrawTileIfVisible': 'present.hpp: redraw_tile_if_visible',
    'BlitTileToRing': 'present.hpp: blit_tile_to_ring',
    'EnterLevelView': 'present.hpp: enter_level_view (body between its two waits)',
    'DrawStatusBarBackground': 'present.hpp: draw_status_bar_background',
    'SetLevelPalette': 'present.hpp: set_level_palette',
    'RenderTallyPanel': 'present.hpp: render_tally_panel',
    'RenderTallyPercent': 'present.hpp: render_tally_percent',
    'ClearDrawPage': 'present.hpp: clear_draw_page',
    'FlipDisplayPage': 'present.hpp: flip_display_page',
    # sound.hpp / input.hpp
    'StartSoundEffect': 'sound.hpp: start_sound_effect',
    'ActivateResourceSlot': 'sound.hpp: activate_resource_slot',
    'KeyboardIsr': 'input.hpp: keyboard_byte',
    'CalibrateJoystick': 'not kept: the reference machine has no joystick (game/input.cpp)',
    'TestHitboxOverlapInset': 'not kept: no caller in the original (player.c)',
    'GetFacingFrontX': 'not kept: no caller in the original (player.c)',
    'PollInputState': 'input.hpp: poll_input_state',
}

OVERRIDE = {
    # player.c routines owned elsewhere
    'TriggerPlayerRespawn': 'player.hpp: kill_player (it only calls TriggerPlayerRespawnCore)',
    'BurstPhysics': 'private to effects.hpp',
    'WaitWhilePaused': 'runtime play flow',
    'dec8_sat': 'core/int.hpp helper', 'inc8_sat': 'core/int.hpp helper',
    'dec16_sat': 'core/int.hpp helper', 'inc16_sat': 'core/int.hpp helper',
    'invoke': 'machine: dropped (recon dispatch helper; tables give the handler enums)',
    # objects.c
    'ApplyBossPartContact': 'private to boss.hpp', 'CheckPlayerBossContact': 'private to boss.hpp',
    'IncrementBossCounter': 'private to boss.hpp', 'CheckHazardHitsBoss': 'private to boss.hpp',
    'BossHit': 'private to boss.hpp', 'CheckBossHits': 'private to boss.hpp',
    'SetGaugeSprites': 'private to boss.hpp', 'DrawLevel9Panel': 'private to boss.hpp',
    'EmitLevel9Sparkles': 'private to boss.hpp',
    'neg16': 'core/int.hpp helper', 'neg8': 'core/int.hpp helper', 'abs16': 'core/int.hpp helper',
    'sar16': 'core/int.hpp helper', 'sar8': 'core/int.hpp helper', 'sat_inc8': 'core/int.hpp helper',
    'sat_dec8': 'core/int.hpp helper',
    'DispatchHandler': 'machine: dropped (recon dispatch helper)',
    # effects.c boss pose
    'FindBossJointOffset': 'private to boss.hpp', 'lo_signed': 'private to boss.hpp',
    'hi_signed': 'private to boss.hpp', 'ComputeBossPose': 'private to boss.hpp',
    'PlaceBossParts': 'private to boss.hpp',
    # level.c
    'UpdatePlayerRenderSlot': 'private to player.hpp',
    'terrain_falling': 'private to level.hpp (update_falling_platform)',
    'terrain_directional': 'private to level.hpp (update_moving_platform)',
    'map_mask': 'private to present.hpp', 'hud_dirty_inc': 'private to present.hpp',
    'ClearBonusLetterRow': 'private to present.hpp', 'BlitHudGlyph': 'private to present.hpp',
    'BlitHudDigit': 'private to present.hpp', 'BlitHudSpriteGlyph': 'private to present.hpp',
    'FormatDecimal32': 'private to present.hpp', 'DrawHudText': 'private to present.hpp',
    'level_finish': 'runtime play flow', 'PlayDeathBounce': 'runtime play flow',
    'UpdateLevelState': 'runtime play flow', 'LevelTransitionStart': 'runtime play flow',
    'RespawnPath': 'runtime play flow', 'LifeLostPath': 'runtime play flow',
    'GameOverPath': 'runtime play flow', 'RestartFromCheckpoint': 'runtime play flow',
    'ShowEndingPicture': 'runtime frontend', 'AnimateTallyPotFlame': 'runtime play flow',
    # render.c
    'LoadLevelTileSet': 'private to level.hpp', 'UploadSpriteTiles': 'renderer only: no state effect',
    'ClassifyTileCache': 'private to level.hpp', 'BuildAnimatedTileTables': 'private to level.hpp',
    'ApplySecretTilePatches': 'private to level.hpp', 'RebaseEntitySpriteRefs': 'private to level.hpp',
    'ScrollEffectSources': 'private to level.hpp', 'SavePristineTriggerRows': 'private to level.hpp',
    'BuildDecorList': 'private to level.hpp', 'copy_words': 'private to level.hpp',
    'copy_bytes': 'private to level.hpp',
    'RevealLevelColumns': 'runtime play flow', 'ClearBlock16x10': 'runtime play flow',
    'ClearStaggeredBlocks': 'runtime play flow', 'RunIrisClose': 'runtime play flow',
    'PresentFrame': 'runtime play flow', 'WaitVerticalRetrace': 'machine: dropped',
    'EnableVideoOutput': 'renderer only: no state effect', 'DisableVideoOutput': 'renderer only: no state effect',
    'CopyColumnStrip': 'renderer only: no state effect', 'ClearDisplayPage': 'present.hpp',
    'BlackoutSpan': 'renderer only: no state effect', 'vmem_or16': 'machine: dropped',
    'vmem_lodsw': 'machine: dropped', 'SetCpuWriteMode': 'machine: dropped',
    'SetLatchCopyMode': 'machine: dropped', 'ProbeVideoMemory': 'machine: dropped',
    'CheckVgaAdapter': 'machine: dropped', 'SetLevelVideoMode': 'present.hpp',
    'DeadVgaReturn': 'machine: dropped',
    # sprites.c (asset-side)
    'MoveSpriteDataUp': 'machine: dropped (asset pipeline)', 'ExpandSpriteFrames': 'machine: dropped (asset pipeline)',
    'BuildFrameOffsets': 'machine: dropped (asset pipeline)', 'LoadSpriteSheet': 'machine: dropped (asset pipeline)',
    # system.c
    'shr8': 'private to input.hpp',
    'ResourceNameAt': 'machine: dropped (resource files)', 'page_in_disk': 'machine: dropped (resource files)',
    'PageInResource': 'machine: dropped (resource files)',
    'resource_sound_update': 'private to sound.hpp', 'activate_slot_body': 'private to sound.hpp',
    'ReadJoystickTimes': 'not kept: the reference machine has no joystick (game/input.cpp)',
    'SetDacBlock0To15IfFlag': 'present.hpp: set_dac_block_0_15',
    'WaitForButtonPressRelease': 'runtime play flow',
    'SetStartupPalette': 'runtime frontend', 'PrintDecimalWord': 'runtime frontend',
    'PrintAsciiz': 'runtime frontend', 'DrawFontChar': 'runtime frontend',
    'SwapInt08Int09Vectors': 'machine: dropped',
    # game.c
    'parse_options': 'GameConfig input (command line)', 'load': 'machine: dropped (resource files)',
    'fill_render_slots': 'runtime play flow (dead store: ResetRenderSlots overwrites it)',
    # screens.c / credits.c helpers
    'DrawFontString': 'runtime frontend', 'TryShowCredits': 'runtime play flow (credits screen: frontend)',
}

# blocking routines declared as game functions: the split description
SPLITS = {
    'UpdatePlayer': 'contains wait: split update_player_begin, life_keys_end_frame -> runtime TryShowCredits gate, WaitWhilePaused -> update_player_after_pause',
    'UpdatePlayerBody': 'contains wait: split as UpdatePlayer',
    'TryCaveTrigger': 'contains wait: split try_cave_trigger_begin -> runtime ClearStaggeredBlocks -> try_cave_trigger_finish -> runtime RevealLevelColumns',
    'EnterLevelView': 'contains wait: split runtime ClearStaggeredBlocks -> enter_level_view -> runtime RevealLevelColumns',
}
WAITS = {'platform_poll', 'platform_tick_wait', 'WaitVerticalRetrace', 'WaitVerticalRetraceStart',
         'WaitNextVerticalRetrace', 'PresentFrame', 'WaitSoundTicks', 'wait_poll'}

DEF_RE = re.compile(r'^((?:static\s+|inline\s+|EXPORT\s+)*)([A-Za-z_][\w\s\*]*?)\b([A-Za-z_]\w*)\s*\(([^;{]*?)\)\s*\{', re.M)


def parse():
    defs, bodies = {}, {}
    for fn in sorted(os.listdir(CDIR)):
        if not fn.endswith('.c'):
            continue
        src = open(os.path.join(CDIR, fn), encoding='utf-8', errors='replace').read()
        for m in DEF_RE.finditer(src):
            name = m.group(3)
            if name in ('if', 'for', 'while', 'switch'):
                continue
            depth = 0
            j = m.end() - 1
            for j in range(m.end() - 1, len(src)):
                if src[j] == '{':
                    depth += 1
                elif src[j] == '}':
                    depth -= 1
                    if depth == 0:
                        break
            defs[name] = (fn, 'EXPORT' in m.group(1))
            bodies[name] = src[m.end():j]
    names = set(defs) | WAITS
    calls = {n: set(c for c in re.findall(r'\b([A-Za-z_]\w*)\s*\(', b) if c in names and c != n)
             for n, b in bodies.items()}
    return defs, calls


def main():
    defs, calls = parse()
    blocking = set(WAITS)
    changed = True
    while changed:
        changed = False
        for n, c in calls.items():
            if n not in blocking and c & blocking:
                blocking.add(n)
                changed = True
    missing_decl = [n for n in DECLARED if n not in defs]
    if missing_decl:
        raise SystemExit('declared labels not in recon C: ' + ' '.join(missing_decl))
    rows, bad = [], []
    for n, (fn, export) in defs.items():
        if export and n.startswith('c_'):
            continue
        if fn in PLUMBING and n not in KEEP:
            continue
        owner = KEEP.get(n) or DECLARED.get(n) or OVERRIDE.get(n) or FILE_OWNER.get(fn, 'machine: dropped')
        if n in SPLITS:
            blk = SPLITS[n]
        elif n in blocking:
            blk = 'contains wait'
        else:
            blk = 'no'
        # a game-module routine must not wait unless it is split
        if blk == 'contains wait' and (owner.startswith('private to') or '.hpp:' in owner) \
                and not owner.startswith('private to present.hpp: renderer'):
            bad.append(n)
        rows.append((fn, n, owner, blk))
    if bad:
        raise SystemExit('game routines that wait without a split: ' + ' '.join(sorted(bad)))
    rows.sort()
    out = ['# Routine map', '',
           'Every routine of the reconstruction\'s `c/*.c` with its native owner (the module headers of',
           '`src/game/`, the runtime, the renderer, or dropped machine code) and whether it waits. A routine',
           'that waits is never a `game/` function: its non-blocking parts are declared separately and the',
           'header comment says what the runtime does between them. Generated by',
           '`tools/state_map/gen_routine_map.py` (`PRE2_RECON_DIR`); `EXPORT c_*` adapters are skipped.',
           '"private to X": implemented inside module X, not declared. "contains wait": the routine itself',
           'or a callee waits for a frame, a key or a timer.', '',
           '## Plumbing files (not listed below)', '',
           '| File | Reason |', '|---|---|']
    for fn in sorted(PLUMBING):
        out.append('| %s | %s |' % (fn, PLUMBING[fn]))
    out += ['', '## Routines', '', '| Label | Recon file | Native owner | Blocking |', '|---|---|---|---|']
    for fn, n, owner, blk in rows:
        assert '|' not in owner + blk, n
        out.append('| %s | %s | %s | %s |' % (n, fn, owner, blk))
    out.append('')
    open(os.path.join(ROOT, 'docs', 'ROUTINE_MAP.md'), 'w', encoding='utf-8', newline='\n').write('\n'.join(out))
    print('routines', len(rows))


if __name__ == '__main__':
    main()
