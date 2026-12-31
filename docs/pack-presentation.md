# Named game art

Run `pre2_definitive --data DIR --export-pack OUT` to make a private catalog
from your local data. Use `--test-pack OUT` for generated replacements at 1×,
2× and 4×. Use `--check-pack OUT` to validate a directory. Supply one or more
`--pack DIR` arguments and enable **HD tiles** or pass `--hd-tiles on`.
The original numbered BMP sheets have been removed.

The catalog declares each level's background tiles and backdrop, sprite cels,
the gorilla's five roles and whole poses, HUD art, and HUD, credits and menu glyphs.
The named player clips follow the original script cursor, including its
repeated frames. Their shared canvas is anchored on the player's native pivot.
Other actors still publish the individual cels their rules select.

The planar compositor records terrain source coordinates after applying the native
animation, retained tile ring, mask, camera and shake. The enhanced picture
samples the packed images at those coordinates. Sprites, foreground tiles,
OR-plotted points, HUD and transition cuts still cover the same pixels. The
live palette includes the current fade. Paint with an alpha channel if a
replacement should blend into the faithful picture.

The gorilla replaces as one draw only when all five parts share an uninterrupted
native draw pass. An intervening dot, missing part, rear-margin clip or special
planar pass falls back to the parts. The original flash and blink effects and
the world-map marker remain in the indexed compositor.

`Scene::objects()` exposes the render slot and generation, the authored level
record, the gorilla's part roles, owner and painter order, overlay attachment,
blink and hit clocks, and the HUD positions. `Scene::text()` exposes credits,
HUD numbers, tally lines and mode and code captions at their original
advances. Debris carries the pickup role once it is eligible for contact. Sound commands keep
their position at the trigger and add the source's slot, generation and
level epoch where available. The enhanced mix stays the default for fresh
settings. Saved choices still apply.

Motion uses the engine's scalar, camera and attachment sampling. Pre2 keeps
its pose selection in `render/motion.cpp`. A regular sprite can take over
from a margin record of the same authored object, and the old record that
reappears after a creature dies starts fresh. Run-ahead keeps the published
sprite list while borrowing the player's next cel. It can insert the
overlay ahead of the published picture and shift the dot order with it.
The general scene sampler instead uses the newer list and matches live
identities. Using it directly would change which cels are visible before
the next publication and where foreground tiles are drawn.

The `engine_tiles` test checks a 2× copy pixel for pixel in the faithful and
wider views. It then changes every other subpixel and checks that the HUD
stays intact. It also checks a backdrop-only pack, removal of the pack, a
2× whole gorilla and pixel-exact fallback when a dot interrupts the parts.
## Music

The pack catalog names each original tracker module under `music/`. Exports
use the game's enhanced stereo mixer at 48 kHz through the first repeated
tracker row, with the return frame in `loopStart`. The score still runs on
the original tracker clock during replacement playback.

A replacement follows the song change and the normal volume, fade and
pause controls. The original faithful mixer combines music and effects into
one 8-bit block. A song with replacement music uses the enhanced effects
mixer during playback so the original music is absent from the mix. The
saved mixer choice applies again with the next unmodified tune.
