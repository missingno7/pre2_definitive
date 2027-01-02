# Named game art

Run `pre2_definitive --data DIR --export-pack OUT` to make a private catalog
from your local data. Use `--test-pack OUT` for generated replacements at 1×,
2× and 4×. Use `--check-pack OUT` to validate a directory. Supply one or more
`--pack DIR` arguments and enable **HD tiles** or pass `--hd-tiles on`.
The original numbered BMP sheets have been removed.

The catalog declares each level's background tiles and backdrop, sprite cels,
the world map, the gorilla's five roles and whole poses, HUD art, and credits and menu glyphs.
The named player clips follow the original script cursor, including its
repeated frames. Their shared canvas is anchored on the player's native pivot.
Other actors still publish the individual cels their rules select.

The planar compositor records terrain source coordinates after applying the native
animation, retained tile ring, mask, camera and shake. The enhanced picture
uses the engine's `place_art` and straight-alpha `over` to sample and blend
pack images at those coordinates. Sprites, foreground tiles,
OR-plotted points, HUD and transition cuts still cover the same pixels. The
live palette includes the current fade. Paint with an alpha channel if a
replacement should blend into the faithful picture.

Painted art keeps its colours in full light and needs no version for the dark. When the palette
differs from the one of the level or screen, `render/painted_light` finds the change of light with
the engine's `ColorShift` and applies it to the art: fades end in black, and the dark room turns
blue. The change is found once per palette for each of three kinds of art (terrain with backdrops
and the map, sprites, HUD and text), and the original's colours count as often as they occur there.
`render_painted_light` holds how near the result is to the live picture.

The gorilla replaces as one draw only when all five parts share an uninterrupted
native draw pass. An intervening dot, missing part, rear-margin clip or special
planar pass falls back to the parts. Original flash and blink use the indexed
passes so their masks keep the VGA effects.

`world-map` replaces the background. The stage marker uses its regular actor
cel binding. The renderer samples this map at its logical scroll position,
composites both layers with the live palette, then filters the fractional
offset at the active pack density. The narrow map keeps its eight-column
right margin. Smooth transitions governs these screen scrolls. MODE and
ENTER CODE captions stay anchored over the moving motif.

Faithful mode keeps the authored viewport, HUD and stepped timing. It accepts
packs and interpolates a requested modern camera so its fine steps remain
visible. Higher-density pack art bypasses the pixel-art enlarger because it
already supplies the additional pixels. Hidden HUD expands the gameplay
view and suppresses the strip on the fixed game-over picture.
Blanked frames suppress all art through the original display gate. Gameplay
interpolation stops at cuts and wipes because those views have no continuous
sprite motion between them.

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
The test checks fractional map translations at densities 1× through 4× in narrow and
wide views, and requires exact equality for a native-density pack of the
original map and marker. It also checks camera debug with a pack in faithful
and interpolated wide views.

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
