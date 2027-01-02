// Full-screen pictures (docs/specification/assets.md section 5) decoded to 8-bit indexed pixels.
// Palettes are kept as stored: 6-bit VGA DAC components (convert with to_rgb8).
#pragma once

#include <span>

#include "assets/types.hpp"

namespace pre2::assets {

// BACK0..BACK5, MOTIF, GAMEOVER: 320x200, 16 colours, four planes of 8000 bytes (32000 bytes).
// The file has no palette (BACKn use the level palette, GAMEOVER game_over_palette()); the result's
// palette is empty. MOTIF takes whatever palette is current when it is shown.
// Source: ShowPlanarPicture / LoadLevel backdrop copy; assets.md 5.1, level-format.md 6.
inline constexpr std::size_t kPlanarPictureBytes = 32000;
Picture decode_planar_picture(std::span<const u8> decoded);

// MENU2: the planar picture followed by a 48-byte palette (16 x RGB, 6-bit) at offset 32000 (32048 bytes).
Picture decode_planar_picture_with_palette(std::span<const u8> decoded);

// TITUS, MENU, CASTLE, THEEND: 768-byte palette (256 x RGB, 6-bit) then 320x200 chunky pixels.
// Accepts the decoded block of at least 64768 bytes (the files carry 1536 bytes of zero padding;
// THEEND decodes one byte longer). Source: ShowMode13PictureFadeIn; assets.md 5.2.
Picture decode_mode13_picture(std::span<const u8> decoded);

// PRESENT: a mode-13h picture followed by the 320x93 logo strip that is drawn over the top of the
// screen while the palette morphs to `morph_palette` (ShowPresentTitle; assets.md 5.2, 6.4).
struct PresentScreen {
    Picture picture;
    IndexedImage logo;      // 320 x 93, colour 0 is an ordinary colour (the strip is copied, not blended)
    Palette morph_palette;  // 256 entries, the palette the screen ends with
};
PresentScreen decode_present_screen(std::span<const u8> decoded);

// MAP.SQZ: 640x200, 16 colours, four planes of 16000 bytes with 80-byte rows (64000 bytes); the palette is
// the program's table (world_map_palette). The world-map scroll window and marker stamp are the
// front end's business (assets.md, "World map").
Picture decode_world_map(std::span<const u8> decoded);

// LEVELH + LEVELI: the 640x415 intro picture. Each file holds two planes of 33200 bytes (80-byte rows):
// LEVELH = colour bits 0 and 1, LEVELI = bits 2 and 3. The palette is 16 greys, 4 * n (assets.md 5.4).
Picture decode_intro_picture(std::span<const u8> level_h, std::span<const u8> level_i);

// Palettes that live in the program image rather than in a file (assets.md section 6).
Palette level_palette(int level);        // LevelPaletteTable, 16 entries, level ids 0..15
Palette startup_palette();                // DAC table in effect before the first level palette
Palette game_over_palette();              // GAMEOVER picture, 16 entries
Palette world_map_palette();              // MAP picture, 16 entries
Palette map_screen_palette();             // MODE / ENTER CODE screens (RunCallbackMapScreen), 16 entries
Palette fade_target_palette();            // the pause/level fade target, 16 entries

}  // namespace pre2::assets
