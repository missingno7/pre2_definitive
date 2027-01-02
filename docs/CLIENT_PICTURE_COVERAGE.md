# Pictures at the display

The engine's pictures are compared with the original before they reach SDL
([verification](VERIFICATION.md)). This page says what is checked of the pixels that a player sees.

| Path | What holds it to the original | Not compared |
| --- | --- | --- |
| Desktop default (faithful, 320 wide) | `client_rgb_desktop`: the pixels read back from SDL against the saved RGB hashes of the original | |
| Android default (wide, interpolation, smooth effects, run-ahead) | `client_rgb_touch`: the same at 400x200, for menus, map, play, exit and the boss of level 8, at the instant of each of the game's steps | The graphics chip of a device, the touch controls and the skipped intro |
| Between two steps | `render_presenter` (motion), `render_fades` (colours), `app_openings` (wipes and the iris, for every filter and packs of 1x to 3x), `run_ahead_pictures` | The original has no such pictures |
| Packs | `engine_tiles` (an equal copy, changed details, the map, the gorilla), `render_painted_light` (painted art in fades and in the dark) | The original has no such pictures |
| Widescreen | `render_wide_screens` (map, menus, HUD fields), and `client_rgb_touch` for the part the original shows | What lies beside it |
| Filters, scaling, pixel shape | `screen_*` and `platform_selftest` compare SDL's pixels with a second compositor | |

The wide map adds columns on the left, MODE and ENTER CODE extend their motif on both sides, and
artwork replaces the eight overscan columns of the original's screens. The test hashes the original
312 visible columns and supplies the known border colour for the rest. In play the part that the
original shows can move within a wide picture, and the HUD's fields move on their own; the test maps
each back to its place. It has no tolerance.

Set `PRE2_CLIENT_RGB_REFERENCES` to the saved `build/ht/pref` directory and configure
`PRE2_GAME_DATA`. `ctest -R '^client_rgb_' --output-on-failure` selects the two checks. They read
original VGA traces and write under the build directory.
