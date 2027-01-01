# Glossary: what things are called in the code

The words to use for names and comments. Three sources name the same things:

- **The reconstruction** (`pre2_recon/docs/specification/glossary.md`): the canonical term for
  every mechanism, derived from the original program. Where it says what a thing *does*, it wins.
- **blues** (`external/refs/blues/p2`, cyxx's independent port of the same game): names from what
  the player sees: the gorilla, the axe, the utensils. Good for words; never a source of rules.
- **The game and its reviews**: the player's words: club, BONUS letters, fridge, lighter, food,
  bonus levels, level codes.

A name in code says what the thing is in the game. Where the reconstruction's term describes the
mechanism and a player's word exists for the same thing, the player's word is the type or variable
name and the mechanism goes in the comment. The original's labels (`UpdateObjectTerrain`,
`PlayerVelX`) appear only as provenance: once in a function's leading comment, in
`docs/ROUTINE_MAP.md` and in `docs/STATE_MAP.md`.

## Numbers

| Concept | In code | Not |
|---|---|---|
| Level | `level` 0..15 (`CurrentLevel`); the player sees stage `level + 1` | stage numbers in code |
| Position | pixels; `x` grows right, `y` grows down; tile = pixel / 16 | `cell` for a pixel |
| Map cell | `cell` = row * 256 + column (the map is 256 columns wide) | `bx` |
| Speed | 1/16 pixel per frame (`vel_x >> 4` is the pixel step) | `vel` without the unit in a comment |
| Frame | one simulation step, three timer ticks (24.28 Hz on the reference machine) | `tick` for a frame |
| Tick | one timer interrupt, 72.8 Hz; a slow tick is every 4th | |
| Random draw | `next_wind_random` (the wind generator: most draws), `step_random_seed` (game/random.hpp); the order of the draws is behaviour | |

## The hero

| Player's word | Code name | Reconstruction | blues |
|---|---|---|---|
| the hero | `player` | PlayerX.., render slot 1 | `objects[1]`, `player_t` |
| what the hero is doing, and the animation that shows it: idle, run, jump, attack, crouch walk, crouch, jump attack, crouch attack, hurt (00h..08h), and the handlers' own 10h..13h | `PlayerAnim` (`sub_anim_key`; `index_of` for the table index) | player state, animation id | |
| the key the running animation script runs under: a state, an animation id, or (the crouched walk, the hurt state) a speed | `AnimKey` (`current_anim_id`; `AnimKey::speed`) | CurrentAnimId | |
| the sprite drawn over the hero: the weapon in his hand, the glider's upper half | `overlay` (`PlayerOverlaySlot`, `slots.overlay`, `set_player_overlay`) | PlayerSprite, render slot 0 | |
| a slot accepted by the game's sprite window | `view_eligible()` | drawn flag, set even on a black blink pass | |
| club: weapon 0, the one the hero starts with (frames 41h, 42h) | `club`, the weapon sprite | overlay sprite, slot 0 | `club_anim_t` |
| the four weapons, by their pickup sprite: club (42h), hammer (EBh, swung: EBh..F0h), axe (61h, thrown: 43h..45h, 5Bh), double axe (115h, thrown: 112h..115h) | `weapon` 0..3 | weapon index | |
| a thrown axe or double axe | `projectile` | followers, slots 2..5 | axe, `club_projectile_t` |
| energy: hearts and pieces of food | `PlayerHealth` (`per_life.health`): `hearts` 0..3 (`kFullHearts`), `pieces` 0..5 (`kPiecesPerHeart` = 6 make a heart) | Energy, EnergyPieces | `player_energy` |
| lives | `lives` | Lives | `player_lifes` |
| charging a strike | `charge_level` | ChargeLevel | |
| flying, gliding, diving | `flight` (`PlayerAirFlags` bits) | flight / glide | `player_flying_flag` |
| hang glider (the owner's word: rogalo); picked up as types 41h..4Ah = frames 76h..7Fh | `glider` mode | alt mode, "flying vehicle" | flying |
| the hero holding the glider: lower body 27h..34h, upper body with the glider 77h..7Fh (its tilt: `pitch`) | `glider` body and overlay frames | alt-mode frames | |
| walking crouched (Down held), also walking into the wind on a slippery floor (the snow level): frame 15h | `crouch_walk` (`kFrameCrouchWalk`) | crawl | |
| falling: frame 0Ch, from the 12th frame of a fall 0Dh (also the frame a game over leaves) | `kFrameFalling`, `kFrameFallingLong` | | |
| bones the hero drops when hurt (46h..49h) | `bones` | energy scatter debris | |
| standing still: out of breath after running or fighting (anim 10h, frames 06h, 07h: a puff of breath) | `out_of_breath` | anim 10h | |
| standing still: the idle fidget, played at fixed times (anim 11h: grin, fist, thumbs up 09h, 0Ah, 08h) | `idle_fidget` | anim 11h | |
| skidding to a stop: still sliding fast the way he faces after letting go of a run (anim 12h, 19h..1Ch: braced, leaning back, dust every fourth frame); sliding backwards shows the standing frame | `skid` | anim 12h | |
| looking around (keypad 5, or Left and Right together; anim 13h, 1Dh, 1Fh: hand over the eyes) | `look_around` | anim 13h | |
| the glider's take-off run, the climb left after take-off | `run_up` (StrokeCounter), `lift` (MomentumCounter) | | |
| look around (keypad 5) | `look` | InputLook | |
| dust puffs (35h..39h) the hero kicks up: a landing after a fall, a skid, a crouched attack, the glider's run-up; also the puff where a weapon hits a secret wall | `dust` (`DustSlot`, `slots.dust`, `life.dust_head`, `update_dust`, `emit_dust`) | trail ring, popup ring, slots 6..10 (PopupRingHead) | |

## Creatures

| Player's word | Code name | Reconstruction | blues |
|---|---|---|---|
| a creature's spawn point, placed in the level | `spawner` (`assets::Spawner`, `live.spawners`, `SpawnerHandler`) | entity | |
| a live creature | `creature` (`CreatureSlot`, `slots.creatures`, `CreatureHandler`) | child, slots 11..22 | monster, `monster_t` |
| what kind of creature: a behaviour, shared by creatures that look different | `kind` 0..12 (the parameters `assets::KindDropper` .. `KindRoller`): dropper, passive, rope bob, rope walker, pendulum, pouncer, wanderer, diver, hopper, patroller, charger, ambusher, roller | kind (enemies.md) | |
| what a creature looks like: its spawner's sprite, rebased by the level's sprite bank, which is also the key of its animation script. Look and behaviour are independent: | named by sprite in comments | | |
| . kind 0 dropper: green dinosaur (160h) | | | |
| . kind 1 passive: spider web (13Dh) | | | |
| . kinds 2, 3, 4: spider on a thread (13Eh), small spider that grows as it comes down (16Eh..171h), swinging spider (13Eh) | | | |
| . kinds 5, 6, 7: bee (14Bh); kind 6 also the bat (1C5h, level 8), kind 7 the pterodactyl (192h, level 2) | | | |
| . kind 8 hopper: frog (159h), green dinosaur (15Dh), sabre-tooth cat (18Ch), and two small hoppers whose species nobody knows (blues names no species, the owner isn't sure): the hopping blob (155h, a brown blob with eyes) and the hopping eye stalk (156h) | | | |
| . kind 9 patroller: bear (139h), dragonfly (14Fh), caveman (163h), vulture (17Eh), penguin (1B9h, level 6) | | | |
| . kind 10 charger, rises out of the ground: bear (17Dh, a mound first), snake (172h), shelled dinosaur (182h) | | | |
| . kind 11 ambusher: flying squirrel (167h) | | | |
| . kind 12 roller: caveman (163h), penguin sliding on its belly (1B8h, level 6) | | | |
| creature's hit points | `hit_points` | +0Fh | `energy` |
| stomps and bounces on a creature | `stomp_count`, `bounce_count` | stomp / pogo count | `hit_jump_counter` |
| a creature dying | `dying` | dying state FFh | |
| creatures turned harmless by utensils | `transformed` | transform remap, EnemyTransformTimer | |

## Things in the level

| Player's word | Code name | Reconstruction | blues |
|---|---|---|---|
| food, toys, tools, cards, a telephone...: the pickups; most are tally items (types 4Bh..A6h), alike except for their points | `pickup` (a placed one: `assets::Pickup`, `live.pickups`; `show_pickups_in_view`) | effect source (ds:8F1D), collectible | items |
| BONUS letters | `bonus_letters` (mask) | BonusLetterMask | `player_bonus_letters_mask` |
| fridge (all five letters, 100,000 points) | `fridge` | | |
| special items, types 2Dh..32h = frames 62h..67h: pot, lighter, stove, fork, knife, spoon (the lighter opens the exit) | `special_items` mask | special items bits 0..5, KeyItemMask | |
| kitchen utensils: fork, knife, spoon | `utensils` | special items bits 3..5 | `player_utensils_mask` |
| food dropped by a treasure cell (6Fh..75h: ice cream, bananas, grapes, fries, doughnut, ham, burger) | `treasure` | treasure cell | |
| poison skull (DCh, DDh; types A7h, A8h): hurts, all energy scatters as food, "YUCK!!" | `skull` | energy scatter | |
| grenade (DEh; A9h): destroys every creature on screen, "SUPER!" | `grenade` | smart bomb | |
| bomb (DFh; AAh): turns every creature on screen into four pickups | `bomb` | transmute | |
| light switch ON / OFF (E9h, EAh; types B4h, B5h) | `light_switch` | lights on / off | |
| water tap (C6h; type 91h): an ordinary tally item like the food, the telephone and the rest (60 points, counted in the percentage); its one extra is that the flies flee for a while (items-and-scoring.md 3, recon c/effects.c loc_885F) | `kWaterTap` | type 91h, firefly flee | |
| hidden pickups popping out of a hit wall | `secret` / `burst` | secret cell, burst particles slots 23..54 | secret bonuses, `thing_t` |
| rising score numbers (4Ah is "100") and words (E4h YUCK!!, E5h EXTRA!, E6h SUPER!) | `score_popup` | score popup, slots 75..90 | scores |
| a breakable wall's rubble: grey stone chips (12Ch, levels 6, 7), brown ones (132h, level 3), yellow stars (134h), red stars (136h, thrown on level 8); its last hit also throws four EXTRA! signs (E5h) | `kGreyChipFrame`, `kBrownChipFrame`, `kYellowStarFrame`, `kRedStarFrame`, `kExtraSignFrame` | rock debris | |
| moving and falling platforms | `platform` (`assets::Platform`, `live.platforms`, `FallingPlatform`, `MovingPlatform`) | terrain entity, slots 91..97 | decor |
| rising block that slides up when the hero nears | `rising_block` | proximity trigger | |
| hidden passage entered by crouching | `cave` | cave trigger | |
| checkpoint | `checkpoint` | checkpoint | `tilemap_start_x_pos` |
| exit, warp to another level; a stage in two parts; the percent totals | `exit`, `warp` (`LevelEnd::Exit`, `LevelEnd::Warp`); `level_after_exit`, `warp_destination`, `warp_return_level`, `keeps_half_of_previous_totals`, `doubles_percent_totals` (game/levels.hpp) | level end mode, WarpLevelTable | |
| the levels the rules single out: the gorilla (2, and its second part 13), the night forest (3), the tower with the tree (5), the snow level (6, and its second part 15), the ice cave (7), the gorilla's castle (8, expert only like 9), the minotaur (9), the final run (14); 10..15 are not on the world map | `kLevelGorilla`, `kLevelGorillaPart2`, `kLevelNightForest`, `kLevelTower`, `kLevelSnow`, `kLevelSnowPart2`, `kLevelIceCave`, `kLevelCastleGorilla`, `kLevelMinotaur`, `kLevelFinalRun`, `on_world_map` (game/levels.hpp) | level numbers | |
| what a level's header asks of the camera: a close vertical follow of a standing hero (and no bounce on a hard landing), no horizontal follow, a view that sinks | `LevelFlags`: `close_vertical_follow`, `hard_landings_bounce`, `follows_horizontally`, `view_sinks` | LevelFlags bits 0, 1, 2 | |
| how a life or the level ends: the game over, the ending, the respawn after a lost life | `GameEnd`, `LevelEnd`, `RespawnCountdown` (`LifeOutcome`) | EndSignal, LevelEndMode, RespawnState | |
| what the hero's feet found: in the air, landed, above the map | `GroundContact` | AirborneFlag | |
| lighter: the item that opens the level exit (frame 63h; the player needs it to leave a level) | `lighter` | key | lighter |
| rope dots: the thread a spider hangs from | `rope_dots` (`step_rope_dots`) | chain dot, DebrisRecord | orbs, `orb_t` (its comment: spider webs) |
| flies around the hero: one appears each time he touches a tile marked with bit 10h; the water tap drives them off (the owner first called them fireflies, as the reconstruction does) | `flies` | fireflies | flies, `fly_t` |
| spider web (13Dh): the sprite of a kind-1 creature, which never moves; also in the attract scene | `web` | passive creature | |
| snow, wind (only the snow level's second part has a wind script that blows) | `update_snow`; `step_wind`, `WindEntry`, `life.wind` (the script's entry and clock), `snow_wind` (its strength) (game/wind.hpp) | flakes, wind, ScriptPointer | |
| lights off, dark zones | `lights_off`, `dark_fade` | lights off, dark-zone fade | |
| the end-of-level count of items: they fall into a cooking pot (62h) on a gas stove (64h) with its flame (68h..6Dh) | `tally`, `pot`, `stove`, `flame` | tally flight, tally props | |

## Bosses

| Player's word | Code name | Reconstruction | blues |
|---|---|---|---|
| the gorilla (levels 2 and 8) | `boss` (sprite boss) | sprite boss, BossState, parts P0..P4 | boss, "gorilla" |
| how provoked the gorilla is (the hero's swings nearby raise it, time calms it; high, it attacks) | `aggression` (`BossWorkspace::fight`) | BossCounter | |
| its parts (the body is the gorilla's chest and shoulders) | `anchor`, `body` (199h..19Bh), `head` (195h..198h, the only part weapons hurt), `guard_arm` (19Ch..19Fh, blocks weapons), `strike_arm` (1A0h) | P0, P1, P2, P3, P4 | `parts[5]` |
| the tree (level 5); the fight's phases by the part to hit: foliage, branch B, branch A, then beaten | `tree` (`level5.tree_*`, `TreePose`, `TreePhase`, `start_tree_fight`) | level 5 tree, Level5Phase | `boss_level5` |
| its parts: two branches ending in a knot (A 1A4h..1A9h, the one the hero bounces on; B 1AAh..1AFh) and its foliage (C 1B0h..1B2h) | `branch_a`, `branch_b`, `foliage` | parts A, B, C | |
| falling leaves (1B3h..1B5h) | `TreeLeaf` (`life.tree_leaves`), shown in render slots 98..102 (`kSlotLeaf0`, `SlotRole::Leaf`) | leaf, L5Projectile, the L5 mirror slots | `leaf_tbl` |
| the minotaur (level 9, the last opponent) | `minotaur` | level 9 boss | `boss_level9` |
| its hazards: a drifting rock (1CAh) and a falling chandelier (1CBh) | `rock`, `chandelier` | | rock, chandelier |
| the boss's energy bar | `gauge` | gauge, slots 108..115 | boss energy bars |

## Screens and flow

| Player's word | Code name | Reconstruction |
|---|---|---|
| title screens, menu | `front_end` | front end, RunFrontEnd |
| world map between levels | `world_map` | map screen, map node |
| level code (password) | `level_code` | level code |
| demo | `demo` | demo playback, input log |
| attract scene: the hero chased by a bear (138h..13Ch) and spiders (13Eh, 13Fh) | `attract_scene`, `chasers` | attract, chaser |
| end of level: iris, walk, tally | `exit_sequence` | exit sequence |
| game over | `game_over` | game over |
| game over: the creatures circling the screen (a bear, a green dinosaur, a penguin) and the fallen hero (1C4h) | `orbiting_creatures`, `fallen_hero` | orbiting creatures |
| "my game is still working in <year>" page | `late_year_page` | late-year credits |
| where the level loop goes after a level: the next level or the front end | `LevelRestart` (`EnterLevel`, `FrontEnd`; `flow.level_restart`) | LevelRestart's argument (AX) |
| the nested frames a level-state sequence runs in: the exit, a bounce, the cave passage, the game over | `SequenceKind` | nested kind |
| the map's memory: the 64K the map lives in, with the level's data past its last row | `level.map`, `fill_map_memory`, `decode_picture_into_map_memory` | the level segment |

## Settled by looking at the sprites

The names above marked with frame numbers were checked against the sprite sheet of the GOG files
(December 2026). The ones still open are asked of the project owner with pictures and recorded
here when answered. Answered by the owner: the club (41h, 42h), the thrown axe (43h, 44h), the
bones dropped when hurt (46h..49h), "100" (4Ah), the crouched walk (15h), the hang glider and its
lower (27h..34h) and upper (77h..7Fh) body frames.

A pickup's sprite frame is its type + 35h (items-and-scoring.md 3); a type is not a frame.

