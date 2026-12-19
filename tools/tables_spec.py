"""Declarative spec of the embedded game tables (read by tools/gen_tables.py).

Every entry names where a table lives in the original program (a DATA offset `ds` or a code
offset `cs`), how its bytes are typed and what it means. The generator reads the bytes from the
reconstruction's rebuilt executable, converts pointers into typed heap references, resolves code
offsets to handler enumerators, and writes src/game/tables/*.hpp and docs/TABLE_MAP.md.

Kinds handled by the generator:
  array     plain numbers: elem u8/i8/u16/i16, optional `inner` (2-D rows)
  rgb       6-bit DAC triples, optional `blocks` (2-D: blocks x colors)
  handlers  code offsets -> enum class enumerators (resolved through pre2_sym.h CS_ labels)
  heap      a pointer-linked script range, emitted whole; refs into it are heap indices
  refarray  DATA pointers -> typed references into a heap (or a block index)
  string    one string (terminator excluded); `strings` several at once
  records   arrays of structs (fields listed in STRUCTS)
  custom    built by a named function in gen_tables.py (derived / quirk tables)

`labels` lists the original labels a constant covers (for docs/TABLE_MAP.md and the coverage
check); `readers` adds readers the automatic ASM scan cannot see (negative displacements,
computed addresses); `notes` goes to TABLE_MAP.md.
"""

RECON_COMMIT = '314aa21537ec5cef08722405405d7ef663025fdd'

# ---- output files -----------------------------------------------------------------------------

HEADERS = {
    'refs': ('refs.hpp', 'Reference and value types shared by the embedded tables.'),
    'math': ('math.hpp', 'Trigonometry and bit-order tables.'),
    'player': ('player.hpp', 'Player: input-to-state map, state dispatch, animation scripts, jump arc, weapons, the glider (player.md).'),
    'physics': ('physics.hpp', 'Tile contact dispatch (physics-and-collision.md 7..9).'),
    'camera': ('camera.hpp', 'Vertical camera step tables (camera.md 3.5).'),
    'sprites': ('sprites.hpp', 'Sprite frame metrics (rendering.md, LoadSpriteSheet).'),
    'entities': ('entities.hpp', 'Spawners and creatures: handler dispatch, creature scripts, transform remap (entities.md).'),
    'boss': ('boss.hpp', 'Boss fight, level-5 tree and level-9 script (bosses.md).'),
    'items': ('items.hpp', 'Scoring, pop-ups and HUD numbers (items-and-scoring.md).'),
    'level': ('level.hpp', 'Per-level tables, wind scripts, file names, proximity-trap fill (level-format.md, level-progression.md, effects.md, proximity-trap-residue.md).'),
    'palettes': ('palettes.hpp', 'Palettes: 6-bit DAC triples as stored, and attribute-controller registers.'),
    'frontend': ('frontend.hpp', 'Front end, world map, code entry and game-over screen (frontend.md, passwords.md).'),
    'text': ('text.hpp', 'Text of the credits and the HUD, and the file names the game loads.'),
    'audio': ('audio.hpp', 'Sound-effect lengths and the AdLib sample level table (audio.md).'),
}

# ---- heaps: pointer-linked script ranges -------------------------------------------------------
# name -> (start ds, end ds exclusive, unit, element type, ref type, doc)
HEAPS = {
    'kPlayerAnimScripts': (0x7B9F, 0x7CDF, 'word', 'u16', 'PlayerAnimRef',
                           'player animation scripts (AnimSeqPtrTable targets): frame words, a negative word is a relative jump in bytes (one jump only, animation.md 2)'),
    'kCreatureScripts': (0xA863, 0xACB7, 'word', 'u16', 'CreatureScriptRef',
                      'child animation scripts: sections `7D01h, kind`, entries keyed by sprite - 138h, 7D00h = start of the death script, negative words = relative byte jumps (entities.md 5). Starts at A863h, the 14-byte loop script after the ChildFrameRemapTable terminator, which ScriptStepBack can reach from the first entry'),
    'kGameOverOrbitPaths': (0xB020, 0xB068, 'word', 'u16', 'GameOverPathRef',
                            'game-over orbiting creature scripts: frame = word + 138h, a negative word is a relative byte jump (frontend.md S14)'),
    'kWindScripts': (0x2D60, 0x2D8A, 'word', 'u16', 'WindScriptRef',
                     'wind scripts: records {time, delta, limit} (3 words); a time word FFFFh ends a script (effects.md 5)'),
    'kBossAnimScripts': (0xA427, 0xA485, 'byte', 'u8', 'BossAnimRef',
                         'boss animation scripts: bytes 00h..7Fh are ops (bit 6 = lowered variant, op = byte & BFh), 80h..FFh are signed relative jumps (bosses.md 2.3)'),
    'kLevel9Scripts': (0xA51B, 0xA571, 'byte', 'u8', 'Level9ScriptRef',
                       'level-9 panel scripts: 00h..7Fh glyph, FFh drift particle, FEh falling particle, FDh sound 2, 80h..FCh signed relative jump (bosses.md 4.2)'),
    'kProjectileScripts': (None, None, 'word', 'u16', 'ProjectileScriptRef',
                           'thrown-weapon frame scripts, extracted from the weapon overlay tables (each ends with a relative jump back into itself)'),
}

# ---- structs ---------------------------------------------------------------------------------
# name -> (header, doc, [(c++ type, field, doc)])
STRUCTS = {
    'Rgb6': ('refs', 'One DAC entry as stored: 6-bit red, green, blue (0..3Fh).',
             [('u8', 'r', ''), ('u8', 'g', ''), ('u8', 'b', '')]),
    'IdleFidgetWindow': ('player', 'A window of SlowTickCount & 1FFh that selects the idle fidget animation (11h).',
                         [('u16', 'start', 'first key of the window'), ('u16', 'end', 'first key after it')]),
    'WeaponOverlayRow': ('player', 'Weapon overlay row: shown while the player body frame equals body_key.',
                         [('u16', 'body_key', 'player frame word & 1FFFh to match'), ('u16', 'overlay_frame', 'overlay sprite frame'),
                          ('i16', 'dx', 'X = PlayerX + (PlayerVelX sar 4) - dx (facing left: + dx, mirrored)'),
                          ('i16', 'dy', 'Y = PlayerY + (PlayerVelY sar 4) - dy')]),
    'ProjectileLaunch': ('player', 'Thrown-weapon launch: the words after a throwing weapon\'s 55AAh row terminator.',
                         [('i16', 'vel_x', 'projectile VelX (negated when facing left)'), ('i16', 'vel_y', 'projectile VelY'),
                          ('ProjectileScriptRef', 'script', 'frame script, also the first frame word')]),
    'WeaponRecord': ('player', 'Weapon record (WeaponOverlayTable, 5 bytes per PlayerWeaponType).',
                     [('u8', 'first_row', 'first row in kWeaponOverlayRows'), ('u8', 'row_count', 'rows before the 55AAh terminator'),
                      ('u8', 'recovery_time', 'WeaponRecoveryTime: AttackRecoveryTimer on the release frame'),
                      ('u8', 'power', 'WeaponPower: PlayerAttackPower (x4 while ChargeLevel != 0)'),
                      ('u8', 'flags', 'WeaponFlags: bit 0 throws a projectile; projectile kind = (flags >> 1) & 3'),
                      ('u8', 'launch', 'index into kProjectileLaunches, kNoLaunch for a melee weapon')]),
    'GliderPoseRow': ('player', 'Glider overlay pose row (ds:7B29, 6 bytes).',
                   [('u16', 'body_key', 'body frame key'), ('u16', 'overlay_frame', 'overlay frame; >= 79h means AltPitchFrames[AltMomentumStep]'),
                    ('i8', 'dx', 'X = PlayerX + dx (mirror: - dx)'), ('i8', 'dy', 'Y = PlayerY + dy')]),
    'FrameMetrics': ('sprites', 'Sprite frame metrics: the four parallel byte tables at 7190h/7191h/752Ah/752Bh (stride 2).',
                     [('u8', 'width', 'FrameWidths: pixels, a multiple of 8'), ('u8', 'height', 'FrameHeights: rows'),
                      ('u8', 'hot_x', 'FrameHotX'),
                      ('u8', 'hot_y', 'FrameHotY as LoadSpriteSheet leaves it: height - stored value (8-bit); the image holds the stored value')]),
    'FrameRemapRange': ('entities', 'Transform remap range (ChildFrameRemapTable, 6 bytes).',
                        [('u16', 'low', 'first frame (138h-based frame space)'), ('u16', 'high', 'last frame'),
                         ('u16', 'replacement', 'shown as replacement + 35h')]),
    'BossOp': ('boss', 'Boss animation op (BossOpTable, 14h bytes).',
               [('std::array<u16, 5>', 'frames', 'frame words F0..F4 of parts P0..P4 (bit 15 = mirror already set)'),
                ('std::array<u8, 5>', 'slot_part', 'part (0..4 = P0..P4) copied to render slot 103 + i')]),
    'BossJoint': ('boss', 'Boss joint (BossJointTable, 6 bytes): child offset for a (parent, child) frame pair.',
                  [('u16', 'parent_frame', 'table frame word a'), ('u16', 'child_frame', 'table frame word b'),
                   ('i8', 'dx', 'X offset (negated when BossMirrored)'), ('i8', 'dy', 'Y offset')]),
    'TreePose': ('boss', 'Level-5 tree part placement {X, Y, frame} (6 bytes).',
                   [('i16', 'x', 'pixels'), ('i16', 'y', 'pixels'), ('u16', 'frame', 'FFFFh = hidden')]),
    'Level9ScheduleEntry': ('boss', 'Level-9 schedule entry {script, repeat count} (4 bytes).',
                            [('Level9ScriptRef', 'script', 'script to run; kLevel9ScheduleWrap marks the wrap entry'),
                             ('u16', 'count', 'loop jumps before the next entry; for the wrap entry the relative move in entries (two\'s complement)')]),
    'PowerOfTen': ('items', 'FormatDecimal32 power (high word first, as stored).',
                   [('u16', 'high', ''), ('u16', 'low', '')]),
    'MapNode': ('frontend', 'World-map stage node in pixels; the marker top-left is (x & ~7, y - 20h).',
                [('u16', 'x', ''), ('u16', 'y', '')]),
}

# ---- enums for dispatch tables ------------------------------------------------------------------
ENUMS = {
    'PlayerStateHandler': ('player', 'Player state handlers (StateHandlers / AltStateHandlers targets; Alt = the glider).'),
    'ProjectileKindHandler': ('player', 'Projectile kind handlers (ProjectileKindHandlers targets).'),
    'TileHandler': ('physics', 'Tile contact handlers (SideTileHandlers, GroundTileHandlers, CeilingTileHandlers targets).'),
    'CreatureHandler': ('entities', 'What a creature does each frame, by its kind (ChildHandlerTable targets, code segment).'),
    'SpawnerHandler': ('entities', 'How a spawner places its creature, by its kind (EntityHandlerTable targets, code segment).'),
}

# The enumerator of each handler routine a dispatch table names: what the handler does in the game.
# The original label stays on the enumerator's line (docs/ROUTINE_MAP.md maps it to the function).
HANDLER_NAMES = {
    # PlayerStateHandler: the player's states (player.md 2)
    'UpdatePlayerStateIdle': 'Idle',
    'UpdatePlayerStateRun': 'Run',
    'UpdatePlayerStateJump': 'Jump',
    'UpdatePlayerStateAttack': 'Attack',
    'UpdatePlayerStateCharge': 'Charge',
    'UpdatePlayerStateCrouch': 'Crouch',
    'UpdatePlayerStateHurt': 'Hurt',
    'UpdatePlayerAltStateBounce': 'GliderUp',
    # ProjectileKindHandler: a thrown weapon's vertical pull
    'ApplyProjectileHeavy': 'Falls',
    'ApplyProjectileLight': 'Rises',
    # TileHandler: the player against a tile's side, ground and ceiling classes
    'SideTileWallImpactHandler': 'OpenSide',
    'SideTileBlockStop': 'Wall',
    'TriggerPlayerRespawn': 'Deadly',
    'GroundTileSnapOrFall': 'NoGround',
    'GroundTileLand': 'Ground',
    'GroundTileLandTraction1': 'Slippery1',
    'GroundTileLandTraction2': 'Slippery2',
    'GroundTileLandTraction3': 'Slippery3',
    'GroundTileReleaseLand': 'DropThroughFloor',
    'CeilingTileNone': 'NoCeiling',
    'CeilingTileHeadBump': 'LowCeiling',
    # CreatureHandler: a creature's behaviour, by its kind (docs/GLOSSARY.md "Creatures")
    'UpdateGroundChild': 'Dropper',
    'CullChildOnly': 'Passive',
    'UpdateBobChild': 'RopeBob',
    'UpdateWalkerChild': 'RopeWalker',
    'UpdateOrbitChild': 'Pendulum',
    'UpdatePounceChild': 'Pouncer',
    'UpdateWanderingChild': 'Wanderer',
    'UpdateLeaperChild': 'Diver',
    'UpdateHopChild': 'Hopper',
    'UpdatePatrolChild': 'Patroller',
    'UpdateChargerChild': 'Charger',
    'UpdateLeapChild': 'Ambusher',
    'UpdateLaunchedChild': 'Roller',
    # SpawnerHandler: how a spawner places its creature, by its kind (kinds 5..8 share one)
    'SpawnDropOverPlayer': 'Dropper',
    'SpawnChildWhenVisible': 'Passive',
    'SpawnFixedChild': 'RopeBob',
    'SpawnChildLatchState37': 'RopeWalker',
    'SpawnChildResetCounters': 'Pendulum',
    'SpawnChildLatched': 'OneShot',
    'SpawnChildWithFlags': 'Patroller',
    'SpawnChildOnPlayerBox': 'Charger',
    'SpawnChildRandomY': 'Ambusher',
    'SpawnChildOnApproach': 'Roller',
}

T = []          # the tables, in output order within each header


def add(**kw):
    T.append(kw)


# ---- math ---------------------------------------------------------------------------------------
add(kind='array', header='math', name='kSineTable', labels=['SineTable'], ds=0x6F90, count=256, elem='i8',
    doc='64 * sin(2*pi*i/256), signed bytes; index is a byte angle (256 per turn)')
add(kind='array', header='math', name='kCosineTable', labels=['CosineTable'], ds=0x7090, count=256, elem='i8',
    doc='64 * cos(2*pi*i/256), signed bytes; the companion of kSineTable')
add(kind='array', header='math', name='kBitReverseTable', labels=['BitReverseTable'], cs=0x2F34, count=256, elem='u8',
    doc='byte i = i with its bit order reversed (XLAT table of the sprite mirror path)', seg='cs',
    notes='code segment (MODULE2); equals reverse8(i)')

# ---- player -------------------------------------------------------------------------------------
add(kind='array', header='player', name='kInputAnimTable', labels=['InputAnimTable'], ds=0x7B7F, count=32, elem='u8',
    doc='input index R<<4 | L<<3 | U<<2 | D<<1 | F -> player state 0..7 (player.md 2)',
    readers=['UpdatePlayer'])
add(kind='handlers', header='player', name='kStateHandlers', labels=['StateHandlers'], ds=0x7D2F, count=9,
    enum='PlayerStateHandler', doc='player state 0..8 -> handler, normal mode',
    notes='entries 9..31 (46 zero bytes up to AltStateHandlers) are never indexed: states are 0..8')
add(kind='handlers', header='player', name='kGliderStateHandlers', labels=['AltStateHandlers'], ds=0x7D6F, count=9,
    enum='PlayerStateHandler', doc='player state 0..8 -> handler with the glider (index + 40h in the shared dispatch)',
    overrides={8: ('BareReturn', "quirk: entry 8 reads past the table into the text 'LE' (word 454Ch), executed as a bare ret: the glider's hurt state does nothing (player.md 2)")},
    notes="entry 8 = text 'LE' read as code (BareReturn)")
add(kind='heap', header='player', name='kPlayerAnimScripts', labels=[],
    entries=[('kPlayerAnimWalkOut', 0x7BA7, 'run script; set directly by LevelTransitionStart, LevelExitNoTally, RunLevelIntroScene'),
             ('kPlayerAnimTallyWalk', 0x7C6B, 'set by ItemTallyPath (walk to the pot)'),
             ('kPlayerAnimTallyCheer', 0x7CAF, 'set by ItemTallyPath (after the tally)')],
    readers=['AdvancePlayerAnim', 'UpdatePlayerStateIdle'],
    notes='unlabeled: follows InputAnimTable (ds:7B9F..7CDE)')
add(kind='refarray', header='player', name='kAnimSeqPtrTable', labels=['AnimSeqPtrTable'], ds=0x7CDF, count=40,
    heap='kPlayerAnimScripts', null=0x0000, null_name='kNoPlayerAnim',
    doc='anim id 0..27h -> script in kPlayerAnimScripts (kNoPlayerAnim where the word is 0: ids 9..0Fh, 14h..1Fh, 22h)',
    readers=['SetPlayerAnim', 'SetPlayerAnimLocked', 'UpdatePlayerStateIdle'])
add(kind='array', header='player', name='kJumpArcVelTable', labels=['JumpArcVelTable'], ds=0x79CE, count=9, elem='i16',
    doc='JumpFrame 0..8 -> PlayerVelY delta (halved with the glider); later frames use gravity (physics-and-collision.md 4)',
    notes='the label spans 30 bytes; words 9..14 are the idle-fidget windows (kIdleFidgetWindows)')
add(kind='custom', header='player', name='kIdleFidgetWindows', builder='idle_windows', labels=[],
    readers=['UpdatePlayerStateIdle'])
add(kind='handlers', header='player', name='kProjectileKindHandlers', labels=['ProjectileKindHandlers'], ds=0x79EC, count=4,
    enum='ProjectileKindHandler', doc='projectile kind (WeaponFlags >> 1) & 3 -> per-frame velocity handler',
    overrides={2: ('Invalid_0022', 'quirk: kind 2 reads past the table into WeaponOverlayRows (data word 0022h); no shipped weapon has it'),
               3: ('Invalid_003A', 'quirk: kind 3 reads data word 003Ah; no shipped weapon has it')},
    readers=['UpdatePlayerProjectiles'], notes='kinds 2 and 3 are data words (player.c header)')
add(kind='custom', header='player', name='kWeapons', builder='weapons',
    labels=['WeaponOverlayRows', 'WeaponOverlayTable', 'WeaponRecoveryTime', 'WeaponPower', 'WeaponFlags'],
    readers=['UpdatePlayerStateAttack', 'UpdatePlayerStateCharge'])
add(kind='array', header='player', name='kGliderPitchFrames', labels=['AltPitchFrames'], ds=0x7B1B, count=7, elem='u16',
    doc='AltMomentumStep 0..6 -> glider overlay frame for pose rows whose frame is >= 79h',
    readers=['UpdatePlayerRenderSlot'])
add(kind='records', header='player', name='kGliderPoseTable', labels=[], ds=0x7B29, count=14, struct='GliderPoseRow',
    doc='glider overlay poses by body frame key; the image ends the list with key 0 (ds:7B7D)',
    readers=['UpdatePlayerRenderSlot'], notes='unlabeled: follows AltPitchFrames; 14 rows + key word 0')

# ---- physics ------------------------------------------------------------------------------------
add(kind='handlers', header='physics', name='kSideTileHandlers', labels=['SideTileHandlers'], ds=0x7D95, count=13,
    enum='TileHandler', doc='SideTileClassTable class -> handler; the table has 3 entries (0 wall impact, 1 wall, 2 deadly) and classes 3..12 read GroundTileHandlers and CeilingTileHandlers behind it',
    notes='quirk: classes 3..12 alias the next two tables (physics-and-collision.md 8); shipped maps use 0..2; classes >= 13 read code-offset words of L5Projectile state (not a table)')
add(kind='handlers', header='physics', name='kGroundTileHandlers', labels=['GroundTileHandlers'], ds=0x7D9B, count=10,
    enum='TileHandler', doc='GroundTypeTable type -> handler; the table has 7 entries and types 7..9 read CeilingTileHandlers behind it',
    notes='quirk: types 7..9 alias CeilingTileHandlers (physics-and-collision.md 7); shipped maps use 0..6; types >= 10 read L5Projectile state')
add(kind='handlers', header='physics', name='kCeilingTileHandlers', labels=['CeilingTileHandlers'], ds=0x7DA9, count=3,
    enum='TileHandler', doc='TileFlagsTable & 0Fh -> head-contact handler',
    notes='indices >= 3 read L5Projectile state (mutable; not in shipped data, physics-and-collision.md 9)')

# ---- camera -------------------------------------------------------------------------------------
add(kind='array', header='camera', name='kVScrollStepTable', labels=['VScrollStepTable'], ds=0x78C6, count=132, elem='u8',
    doc='distance to the target row (px) -> scroll step (px), fine steps', readers=['UpdateVerticalCamera', 'RunFrontEnd'])
add(kind='array', header='camera', name='kVScrollCoarseStepTable', labels=['VScrollCoarseStepTable'], ds=0x794A, count=132, elem='u8',
    doc='distance (px) -> step (px), coarse steps (VScrollDirtyStepPtr image value)', readers=['UpdateVerticalCamera'])
add(kind='custom', header='camera', name='kVScrollStepReadWindow', builder='vscroll_window', labels=[],
    readers=['UpdateVerticalCamera'])

# ---- sprites ------------------------------------------------------------------------------------
add(kind='custom', header='sprites', name='kFrameMetrics', builder='frame_metrics',
    labels=['FrameWidths', 'FrameHeights', 'FrameHotX', 'FrameHotY', 'MapMarkerFrameSize'],
    readers=['DrawSpriteObjects', 'TestHitboxOverlap', 'TestHitboxOverlapInset', 'LoadSpriteSheet', 'BuildFrameOffsets',
             'MoveSpriteDataUp', 'ShowWorldMapScrollIn', 'UpdatePlayerTileContact', 'LandPlayerOnGround'])

# ---- entities -----------------------------------------------------------------------------------
add(kind='handlers', header='entities', name='kCreatureHandlers', labels=['ChildHandlerTable'], cs=0x6AA9, count=13, seg='cs',
    enum='CreatureHandler', doc='owner entity kind (& 7Fh) -> per-frame child handler',
    notes='code segment (MODULE3); kinds 13..127 would index past the table, no shipped data uses them (entities.md 5)')
add(kind='handlers', header='entities', name='kSpawnerHandlers', labels=['EntityHandlerTable'], cs=0x6AC3, count=13, seg='cs',
    enum='SpawnerHandler', doc='entity kind (& 7Fh) -> spawn handler',
    notes='code segment (MODULE3)')
add(kind='records', header='entities', name='kTransformFrameRemap', labels=['ChildFrameRemapTable'], ds=0xA801, count=16,
    struct='FrameRemapRange', doc='EnemyTransformTimer remap: first range with frame <= high; frame >= low -> replacement + 35h, script held (entities.md 5)',
    extra=[('kTransformFrameRemapEnd', 'u16', 0xFFFF, 'low word of the terminator entry (ds:A861): the search ends there because every frame is below it')],
    readers=['UpdateObjects'], notes='16 ranges + terminator low word FFFFh; the bytes after it (A863h..A870h) are a script, in kCreatureScripts')
add(kind='heap', header='entities', name='kCreatureScripts', labels=['ChildScriptTable'],
    entries=[('kCreatureScriptSearchStart', 0xA871, 'UpdateObjects starts the section search here (bx = A86Fh + 2): first `7D01h, kind` header'),
             ('kIntroSceneCreatureScript', 0xAB4B, 'RenderSlot2Script set by RunLevelIntroScene (StepSpriteAnimation)')],
    readers=['UpdateObjects', 'SkipScriptToMarker', 'ScriptStepForward', 'ScriptStepBack', 'StepSpriteAnimation', 'RunLevelIntroScene'],
    not_pointers={0xA86F: 'UpdateObjects search base; the search reads from +2 (kCreatureScriptSearchStart)',
                  0xAA55: 'the sentinel value AA55h (ClassifyTileCache, ComputePasswordCode), not an address'},
    notes='quirk: the key search has no bound and the first equal word wins (entities.md 5)')
add(kind='array', header='entities', name='kPlayerBoxSpawnOffsets', labels=['PlayerBoxSpawnOffsets'], ds=0xA343, count=8, elem='i16',
    doc='entity kind 10 spawn: child X = PlayerX + offset, cycled by PlayerBoxSpawnIndex / 2', readers=['SpawnChildOnPlayerBox'])

# ---- boss ---------------------------------------------------------------------------------------
add(kind='heap', header='boss', name='kBossAnimScripts', labels=['BossAnimScripts'],
    entries=[('kBossAnimDormant', 0xA427, 'state 0 (player far); also the image value of BossAnimCursor'),
             ('kBossAnimWatch', 0xA434, 'state 1'),
             ('kBossAnimApproach', 0xA43B, 'state 2 before the leap'),
             ('kBossAnimLeap', 0xA45E, 'leap / retreat take-off'),
             ('kBossAnimFallStrong', 0xA460, 'falling, BossEnergy >= 64h; retreat fall'),
             ('kBossAnimFallWeak', 0xA462, 'falling, BossEnergy < 64h'),
             ('kBossAnimAttackFall', 0xA464, 'state 3 (attack), falling (bosses.md 2.3)'),
             ('kBossAnimAttackMid', 0xA46B, 'state 3 (attack), grounded, mid range (bosses.md 2.3)'),
             ('kBossAnimAttackClose', 0xA470, 'state 3 (attack), grounded, BossDistX <= 19h (bosses.md 2.3)'),
             ('kBossAnimPound', 0xA475, 'state 4 (pound) (bosses.md 2.3)'),
             ('kBossAnimStagger', 0xA47E, 'state 5 (hit stagger) (bosses.md 2.3)'),
             ('kBossAnimDefeatRise', 0xA480, 'state 6 (defeat rise) (bosses.md 2.3)')],
    readers=['UpdateBossFight'], notes='BossAnimCursor / BossAnimPtr / BossAnimLatch hold BossAnimRef values (state)')
add(kind='custom', header='boss', name='kBossOpTable', builder='boss_ops', labels=['BossOpTable'],
    readers=['UpdateBossFight', 'PlaceBossParts', 'ComputeBossPose'])
add(kind='records', header='boss', name='kBossJointTable', labels=['BossJointTable'], ds=0xA6ED, count=46, struct='BossJoint',
    doc='joint offsets searched by exact (parent, child) frame pair (FindBossJointOffset)', readers=['FindBossJointOffset'],
    notes='quirk: the search has no bound; every pair the 19 ops use is present (bosses.md 2.6)')
add(kind='records', header='boss', name='kTreeBranchAPoses', labels=['Level5PartAPoses'], ds=0xA485, count=4, inner=2,
    struct='TreePose', doc='branch A (the one the hero bounces on) pose row 0..3 (3 = hit) -> {slot 107, slot 106}', readers=['UpdateLevel5Sequence'])
add(kind='records', header='boss', name='kTreeBranchBPoses', labels=['Level5PartBPoses'], ds=0xA4B5, count=4, inner=2,
    struct='TreePose', doc='branch B pose row 0..3 (3 = hit) -> {slot 105, slot 104}', readers=['UpdateLevel5Sequence'])
add(kind='records', header='boss', name='kTreeFoliageFrames', labels=['Level5PartCFrames'], ds=0xA4E5, count=3,
    struct='TreePose', doc='foliage frame 0..2 -> slot 103', readers=['UpdateLevel5Sequence'])
add(kind='custom', header='boss', name='kTreeBranchAPoseRowFF', builder='l5_row_ff', labels=[],
    readers=['UpdateLevel5Sequence'])
add(kind='custom', header='boss', name='kLevel9Schedule', builder='l9_schedule', labels=['Level9Schedule'],
    readers=['RunLevel9Script'])
add(kind='heap', header='boss', name='kLevel9Scripts', labels=['Level9Scripts'],
    entries=[('kLevel9ScriptIdle', 0xA51B, 'S1: glyph 1 x12, glyph 4 x12; also the image value of Level9ScriptPtr'),
             ('kLevel9ScriptHit', 0xA534, 'H1: played on a hit'),
             ('kLevel9ScriptEveryFourthHit', 0xA540, 'S3: every 4th hit, and a schedule entry'),
             ('kLevel9ScriptGlance', 0xA55A, 'S2: schedule entry')],
    readers=['RunLevel9Script'])

# ---- items --------------------------------------------------------------------------------------
add(kind='array', header='items', name='kBonusPointTable', labels=['BonusPointTable'], ds=0xA353, count=17, elem='u16',
    doc='score per item class 0..10h (= pop-up frame 4Ah..5Ah): 10 .. 10000', readers=['SpawnDebrisElement'])
add(kind='custom', header='items', name='kBonusItemClass', builder='bonus_item_class', labels=['BonusItemClass'],
    readers=['ProcessPlayerContacts', 'ItemTallyPath'])
add(kind='array', header='items', name='kStompPopupFrames', labels=['StompPopupFrames'], ds=0xA3E5, count=6, elem='u16',
    doc='repeated-stomp pop-up frame by (stomp count >> 1): stomps 2, 4, 6, 8, 10 spawn entries 1..5; entry 0 is never read here',
    readers=['ProcessPlayerContacts'], notes='word 0 low byte 9Bh is also BonusItemClass[70h] (see kBonusItemClass)')
add(kind='array', header='items', name='kKillPopupCounts', labels=['KillPopupCounts'], ds=0xA3F1, count=6, elem='u8',
    doc='score pop-up pieces per destroyed child, index (hit counter >> 3) & 7',
    readers=['DestroyObjectWithDebris'], notes='indices 6 and 7 would read BossStateTimer (state); unreachable (counter < 30h)')
add(kind='records', header='items', name='kPowersOfTen', labels=['PowersOfTen'], ds=0x6F5E, count=10, struct='PowerOfTen',
    doc='1, 10, ..., 10^9 as (high, low) words; FormatDecimal32 walks from the last entry down', readers=['FormatDecimal32'])
add(kind='array', header='items', name='kBonusLetterPositions', labels=['BonusLetterPositions'], ds=0x6F86, count=5, elem='u16',
    doc='HUD draw-page byte offsets of the five BONUS letters', readers=['UpdateHud'])

# ---- level --------------------------------------------------------------------------------------
add(kind='array', header='level', name='kWarpLevelTable', labels=['WarpLevelTable'], ds=0x2CF6, count=10, elem='u8',
    doc='stage 0..9 -> warp destination level (0Ah..0Eh), FFh = none; entry 6 = 00h only marks stage 6 as two-part for the percent totals',
    readers=['UpdateLevelState', 'LoadLevel'])
add(kind='custom', header='level', name='kWarpReverseScan', builder='warp_reverse', labels=[], readers=['UpdateLevelState'])
add(kind='refarray', header='level', name='kLevelPaletteIndex', labels=['LevelPaletteTable'], ds=0x2D00, count=16,
    block=(0x2AAC, 48, 12, 'kLevelPaletteBank'),
    doc='level -> block of kLevelPaletteBank (the image holds DATA pointers 2AACh + 48 * block)',
    readers=['SetLevelPalette', 'CheckVgaAdapter'])
add(kind='array', header='level', name='kLevelMusicSlot', labels=['LevelMusicSlot'], ds=0x2D20, count=16, elem='u8',
    doc='level -> resource slot of its music (kResourceFileNames)', readers=['LevelRestart'])
add(kind='array', header='level', name='kLevelMapRowsTable', labels=['LevelMapRowsTable'], ds=0x2D30, count=16, elem='u8',
    doc='level -> map rows (MapRows)', readers=['LoadLevelTileSet'])
add(kind='heap', header='level', name='kWindScripts', labels=[], jumps=False,
    entries=[], readers=['UpdateWindAndFlakes'],
    notes='unlabeled: follows LevelScriptTable (ds:2D60..2D89); 2D62h is an unused copy of the level-15 script')
add(kind='refarray', header='level', name='kLevelWindScript', labels=['LevelScriptTable'], ds=0x2D40, count=16,
    heap='kWindScripts', doc='level -> wind script (levels 0..0Eh: the empty script, 0Fh: three ramps)',
    readers=['LoadLevel', 'ResetLevelState'])
add(kind='array', header='level', name='kBackFileChar', labels=['BackFileCharTable'], ds=0x2D96, count=16, elem='char',
    doc="level -> backdrop digit of BACK<c>.SQZ", readers=['LoadLevel'],
    notes="the label's 20-byte row ends with 'BACK', the start of the name template at 2DA6h")
add(kind='custom', header='level', name='kLevelFileNames', builder='level_files', labels=[], readers=['LoadLevel'])
add(kind='custom', header='level', name='kTrapFillLevel8Width2', builder='trap_fill', labels=[], readers=['UpdateProximityTriggers'])
add(kind='custom', header='level', name='kStrayTileGraphic', builder='stray_tile', labels=[], readers=['UploadSpriteTiles'])

# ---- palettes -----------------------------------------------------------------------------------
add(kind='rgb', header='palettes', name='kStartupDacTable', labels=['StartupDacTable'], ds=0x287E, count=16,
    doc='DAC 0..15 of the text screens (credits): black, black, three greens, a yellow-to-brown ramp', readers=['SetStartupPalette'])
add(kind='rgb', header='palettes', name='kLevelPaletteBank', labels=['LevelPaletteBank'], ds=0x2AAC, count=16, blocks=12,
    doc='level palettes, DAC 0..15 per block (kLevelPaletteIndex); block 8 (ds:2C2C) has no level', readers=['SetLevelPalette'])
add(kind='rgb', header='palettes', name='kDarkPalette', labels=['DarkPalette'], ds=0xACB7, count=16,
    doc='dark-zone fade target, DAC 0..15 (StepPaletteFade; effects.md)', readers=['StepPaletteFade'])
add(kind='rgb', header='palettes', name='kPresentMorphPalette', labels=['PresentMorphPalette'], ds=0xACE7, count=256,
    doc='PRESENT title morph target, DAC 0..255', readers=['ShowPresentTitle'])
add(kind='rgb', header='palettes', name='kGameOverPalette', labels=['GameOverPalette'], ds=0xAFE8, count=16,
    doc='DAC 0..15 of the game-over screen', readers=['RunGameOverScreen'])
add(kind='rgb', header='palettes', name='kWorldMapPalette', labels=['WorldMapPalette'], ds=0xB0E8, count=16,
    doc='DAC 0..15 of the world map (MAP.SQZ)', readers=['ShowWorldMapScrollIn'])
add(kind='rgb', header='palettes', name='kMapScreenPalette', labels=['MapScreenPalette'], ds=0xB118, count=16,
    doc='DAC 0..15 of the callback map screens (MODE, ENTER CODE)', readers=['RunCallbackMapScreen'])
add(kind='array', header='palettes', name='kAttributePaletteRegs', labels=['AttributePaletteRegs'], ds=0x2A63, count=17, elem='u8',
    doc='attribute-controller palette registers 0..15 (identity) + overscan 0 (INT 10h AX=1002h) of the level video mode',
    readers=['SetLevelVideoMode'])
add(kind='array', header='palettes', name='kPictureAttributePaletteRegs', labels=[], ds=0x28B0, count=17, elem='u8',
    doc='the same identity registers + overscan, set by the 640x480 intro picture (ShowIntroBody)',
    readers=['ShowIntroBody'], notes='unlabeled: the 17 bytes after the PictureSegment word')

# ---- frontend -----------------------------------------------------------------------------------
add(kind='records', header='frontend', name='kMapNodes', labels=['MapNodeTable', 'MapNodeTableY'], ds=0xB148, count=10,
    struct='MapNode', doc='stage 0..9 -> world-map node', readers=['ShowWorldMapScrollIn'],
    notes='no bound: levels >= 0Ah have no node and are never shown on the map')
add(kind='string', header='frontend', name='kCodeScanCharTable', labels=['CodeScanCharTable'], ds=0xB068, length=128,
    doc="ENTER CODE key map: scan code -> '0'..'9', 'A'..'F' or '-'", readers=['UpdateCodeEntryFrame'],
    notes='an identical unreferenced copy lies at ds:2301 (padding after VolumeTable)')
add(kind='string', header='frontend', name='kGameOverLetters', labels=['GameOverLetters'], ds=0xB018, length=8,
    doc='the letters G A M E O V E R, one sprite each', readers=['RunGameOverScreen'])
add(kind='heap', header='frontend', name='kGameOverOrbitPaths', labels=['GameOverOrbitPaths'],
    entries=[('kGameOverOrbitPath0', 0xB020, 'first orbiting creature'),
             ('kGameOverOrbitPath1', 0xB032, 'second'),
             ('kGameOverOrbitPath2', 0xB054, 'third')],
    readers=['RunGameOverScreen', 'UpdateGameOverSprites'])
add(kind='string', header='frontend', name='kTextEnterCode', labels=[], ds=0xB175, term=0,
    doc='map-font text of the code screen', readers=['UpdateCodeEntryFrame'])
add(kind='string', header='frontend', name='kTextMode', labels=[], ds=0xB180, term=0,
    doc='map-font text of the mode screen', readers=['UpdateModeSelectFrame'])
add(kind='string', header='frontend', name='kTextBeginner', labels=[], ds=0xB185, term=0,
    doc='mode choice, ExpertFlag 0', readers=['UpdateModeSelectFrame'])
add(kind='string', header='frontend', name='kTextExpert', labels=[], ds=0xB18E, term=0,
    doc='mode choice, ExpertFlag 1', readers=['UpdateModeSelectFrame'])

# ---- text ---------------------------------------------------------------------------------------
add(kind='string', header='text', name='kTextLevelCompleted', labels=[], ds=0x7D7F, term='$',
    doc="HUD text of the tally panel ('$'-terminated in the image)", readers=['RenderTallyPercent'],
    notes='also read as AltStateHandlers[8] (the BareReturn quirk)')
add(kind='string', header='text', name='kTextScore', labels=[], ds=0x7D8F, term='$',
    doc="HUD text of the tally panel ('$'-terminated in the image)", readers=['RenderTallyPanel'])
add(kind='strings', header='text', name='kLateYearCreditsText', labels=[], ds=[0x28CA, 0x28D6, 0x28F2, 0x28F6, 0x291B],
    doc='late-year credits lines in print order (the year is printed between lines 1 and 2)', readers=['ShowLateYearCredits'])
add(kind='strings', header='text', name='kCreditsText', labels=[],
    ds=[0x2930, 0x2955, 0x2960, 0x297F, 0x2990, 0x29A5, 0x29B6, 0x29C0, 0x29E4],
    doc='credits screen lines in print order', readers=['ShowCreditsScreen'])
add(kind='strings', header='text', name='kResourceFileNames', labels=[], ds='resource_names',
    doc='resource slot 0..17 -> file name (music modules and pictures)', readers=['ResourceNameAt', 'PageInResource', 'InitResourceMemory'])
add(kind='string', header='text', name='kFileKeyb', labels=[], ds=0x000C, term=0, doc='startup: demo input log and keyboard data', readers=['ProgramEntry'])
add(kind='string', header='text', name='kFileAllFonts', labels=[], ds=0x0015, term=0, doc='startup: fonts and HUD graphics', readers=['ProgramEntry'])
add(kind='string', header='text', name='kFileFront', labels=[], ds=0x0022, term=0, doc='startup: foreground tile graphics (OptionBits bit 1)', readers=['ProgramEntry'])
add(kind='string', header='text', name='kFileCastle', labels=[], ds=0x002C, term=0, doc='picture shown before levels 8..9 in beginner mode', readers=['LevelRestart'])
add(kind='string', header='text', name='kFileSample', labels=[], ds=0x0859, term=0, doc='sound-effect sample bank', readers=['InitSoundDevices'])
add(kind='string', header='text', name='kFileSprites', labels=[], ds=0x2A2E, term=0, doc='sprite sheet', readers=['LoadSpriteSheet'])
add(kind='strings', header='text', name='kIntroPictureFiles', labels=[], ds=[0x2A0C, 0x2A17, 0x2A22],
    doc='ShowIntroBody loads in order (the first load is overwritten by the second)', readers=['ShowIntroBody'])
add(kind='string', header='text', name='kFileTheEnd', labels=[], ds=0x6BA0, term=0, doc='ending picture', readers=['ShowEndingPicture'],
    notes='unlabeled, inside the IrisPointY range')
add(kind='string', header='text', name='kFilePresent', labels=[], ds=0xA2F8, term=0, doc='title picture', readers=['ShowPresentTitle'])
add(kind='string', header='text', name='kFileTitus', labels=[], ds=0xA304, term=0, doc='publisher picture', readers=['ShowTitusScreen'])

# ---- audio --------------------------------------------------------------------------------------
add(kind='custom', header='audio', name='kSfxLength', builder='sfx_length', labels=['SfxLength', 'SfxStart'],
    readers=['StartSoundEffect', 'InitSoundDevices'])
add(kind='array', header='audio', name='kAdlibLevelTable', labels=['AdlibLevelTable'], ds=0x0F05, count=128, elem='u8',
    doc='AdLib sample output: OPL attenuation for index (sample xor 80h) >> 1', readers=['SampleTimerIsr'],
    notes='AdLib sample path only (not the reference configuration); bytes 0F85h..0FEEh after index 127 are unreachable')

# ---- dispositions of the DATA labels that are not emitted -----------------------------------------
# Labels absent from the inventory (game-state.md section 8) or whose inventory class needs a note.
DISPOSITION = {
    'MapMarkerFrameOffset': 'derived: FrameDataOffsets[457], written by LoadSpriteSheet (BuildFrameOffsets); sprite-sheet layout, not a table',
    'MapMarkerFrameSegment': 'derived: FrameDataSegments[457], written by LoadSpriteSheet (BuildFrameOffsets); sprite-sheet layout, not a table',
    'VgaProbePalette': 'platform: not needed (CheckVgaAdapter writes 10 colours to DAC 40h..49h and reads them back)',
    'XmsHeaderBuffer': 'platform: not needed',
    'EffectJumpTable': 'platform: not needed (tracker effect dispatch; the audio port has its own: IgnoreEffect x11, EffectVolumeSlide, EffectPositionJump, EffectSetVolume, EffectPatternBreak, EffectSetSpeed)',
    'PeriodTable': 'platform: not needed (tracker; read only by the pattern rewrite, which reads 36 words: index 35 = StepTable[0])',
    'StepTable': 'platform: not needed (tracker)',
    'VolumeTable': 'platform: not needed (mixer; built at start-up)',
    'ResourceSlotList': 'platform: not needed (cache placement order)',
    'ResourceSizeKb': 'platform: not needed (cache sizes)',
    'ResourceFlags': 'platform: not needed (cache location codes; bit 08h marks pictures, evident from the file names)',
    'DecimalDigitBuffer': 'state: see STATE_MAP (FormatDecimal32 output)',
    'LevelTemplate': 'state: see STATE_MAP (pristine copy of the level block, written by LoadLevel)',
    'TextCursorOffset': 'state: see STATE_MAP (DrawFontString cursor; inventory line stale)',
    'TextFontBank': 'state: see STATE_MAP (DrawFontString font phase; inventory line stale)',
}

# Inventory classes that are state although the class string contains C (C/L/X, C/S/X): screen state.
STATE_CLASS_PREFIXES = ('S', 'G', 'L', 'F', 'T', 'X', 'U', 'C/L/X', 'C/S/X')

# Readers that the automatic scan cannot attribute (negative displacements, computed addresses).
EXTRA_READERS = {
    'kBonusPointTable': ['SpawnDebrisElement (via [bx-5CADh])'],
    'kStompPopupFrames': ['ProcessPlayerContacts (via [bx-5C1Bh])'],
    'kKillPopupCounts': ['DestroyObjectWithDebris (via [bx-5C0Fh])'],
    'kCodeScanCharTable': ['UpdateCodeEntryFrame'],
}
