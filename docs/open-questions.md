# Open questions

The game follows the GOG program as the reconstruction describes it. The sections named here are
under `docs/specification` in the reconstruction's checkout. What differs on purpose is in
[Deviations](DEVIATIONS.md).

## Not known

| Question | What is known | The missing observation |
|---|---|---|
| The cells that the rising blocks of level 8 leave behind on a real machine | They are bytes of memory that the program never writes. They are 0 here, as in the reconstruction (`proximity-trap-residue.md` §7). | A picture or a memory dump of that level on a real machine or an emulator with a known boot. |
| The sound after the last sample of a song when the song is loaded for the second time | The first sixteen bytes behind it come from earlier loads. The values of the first load are used each time (`kSongTails`, [sound notes](../src/audio/README.md)). | The bytes at each later load, in the order in which a player meets the songs. |
| A kill while all sixteen score popups are on the screen | The rule is the reconstruction's line by line, and `game_score_popup` holds it. Searches reached sixteen popups in level 8, but no creature died in those 44 frames. | One play of that moment in both programs. |

## Faults of the original that look like mistakes here

They are rules of the game, and a comparison with the original fails without them.

| Where | What happens |
|---|---|
| `player.hpp`, `kOpeningChargeWord` | Down and a direction on the first frame of a life show a frame without a picture, but with a size. |
| `player_weapons.cpp`, `throw_projectile` | An axe starts where the swing showed it one frame earlier. |
| `effects_hits.cpp`, `kill_creature` | A full popup pool shortens the last popup again. |
| `effects_contacts.cpp`, the grenade | It also kills creatures that are already dying, which moves their script on to another creature's death. |
| `boss_level5.cpp`, `branch_a_row` | A hit at the wrong moment of the last phase removes the branch for up to 190 frames. |
| `camera.cpp`, `vertical_scroll_step` | Outside its table the camera's step is a byte of other data. |
| `level_triggers.cpp`, `trap_fill_row` | A rising block leaves foreign tiles behind. |
| `assets/level.cpp`, `level_cells` | Creatures and pieces above the map meet walls made of the backdrop's bytes. |
| `audio/core/quirks.hpp` | The mixer reads past a sample and writes a loop end into another channel. |

## To do

- The README's pictures of the settings, the gamepad page, the touch controls and their editor show
  the interface from before the shared menu. `tools/capture_media.sh` makes the first and the third
  again, the other two need a capture of their own.
- Smooth effects and painted packs have been seen on Windows only, in software and with Direct3D. In
  the dark room a pack of 4x costs about 5 ms more for each wide picture there; no phone was measured.
