# Packs of artwork

The format and the commands are the engine's
([packs](https://github.com/missingno7/definitive_engine/blob/main/docs/packs.md)). This page says
what this game adds.

`pre2_definitive --data DIR --export-pack OUT` writes a private catalog of your own game files.
`--test-pack OUT` makes generated art of 1x, 2x and 4x, `--check-pack DIR` checks a pack. Load one or
more with `--pack DIR` and switch **Pack artwork** on (`--pack-artwork on`).

## What can be replaced

Background tiles and backdrop of each level, every sprite cel, the clips of the hero, the five
parts of the gorilla and its whole poses, the world map, the art of the HUD, and the letters of the
credits and menus. Foreground tiles, points, the title pictures and the pattern behind the menus
stay original.

- **Terrain** keeps the original's animation, masks, camera and shake: the picture remembers for
  each pixel which place of which tile or backdrop it shows, and the pack's art is laid there.
  Sprites, points, the HUD and transitions cover the same pixels as before.
- **The hero's clips** follow the original script, with its repeated frames. Their shared canvas is
  anchored on his own pivot. Other actors show the single cels that their rules choose.
- **The gorilla** is one picture only when all five parts are drawn in one go. A point between them,
  a missing part or a special drawing pass falls back to the parts.
- **Flash and blink** use the original's masks, never the pack.
- **The world map** lies behind the stage marker, which uses the cel of its own. Between two steps
  of the scroll both move by a fraction at the density of the pack. The narrow map keeps its right
  margin of eight columns.

Packs work in every mode. Art that is denser than the original is not put through the image filters
that enlarge pixels.

## Light

Indexed art takes the live palette. Painted art keeps its own colours in full light and needs no
version for the dark: when the palette differs from the one of the level or screen,
`render/painted_light` finds the change of light with the engine's `ColorShift` and applies it, with
exact and with smooth effects. Fades end in black, and the dark rooms turn blue.

The change is found once for each palette and for each of three kinds of art: terrain with
backdrops and the map, sprites, and the HUD with text. The original's colours count as often as they
occur in that kind, with a small share for every other, so that art with more colours than the
original keeps to the whole palette. With each colour counted once the terrain would be about half
as near, with one change for all kinds the HUD. `render_painted_light` says how near it is: about 15 to 20 of 255 on average in the darkest
room, where art left alone is 60 to 110 away.

Transitions cover painted art like any other ([transitions](ARCHITECTURE.md#transitions)).

## Music

The catalog names each tune under `music/`. An export is the enhanced stereo mix at 48 kHz up to
the first repeated row, with the place where it returns in `loopStart`. The score still runs on the
original's clock while a replacement plays.

A replacement follows the change of songs and the normal volume, fade and pause. The original mixer
makes one block of music and effects, so a song with a replacement uses the enhanced mixer for the
effects while it plays. The player's choice holds again with the next tune that has none.

The catalog lists the sound effects under `sound/` to listen to. The program does not play
replacements for them.
