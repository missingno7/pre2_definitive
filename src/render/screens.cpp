// The screen renderer (render/screens.hpp). Each kind of game/scene_screens.hpp is drawn the way
// the original builds that picture in video memory:
//   Picture       the decoded 320x200 picture (+ PRESENT's 320x93 logo strip over rows 0..92);
//   TextPage      DrawFontChar cells (ALLFONTS bytes, 4 planes x 12 rows, MSB left) over colour 0,
//                 with ALLFONTS bytes 3Dh..3Eh replaced by the font segment word (assets.md 8.1);
//   Ring          the CRTC window over the 8 KiB ring (start, pel pan, 312 visible columns);
//   IntroScene    MENU2 over 200 rows + the sprite pass (rows 0..175);
//   GameOver      the strip of FineScroll (200 black rows above the GAMEOVER picture), the
//                 sprite pass (rows 0..175), the page's HUD (rows 176..199);
//   IntroPicture  the 640x415 picture on a 640x480 cleared screen.
// The sprite blitter and the HUD art are the gameplay renderer's (render/blit.hpp).
#include "render/screens.hpp"

#include <algorithm>
#include <vector>

#include "render/blit.hpp"

namespace pre2::render {

namespace {

constexpr int kWidth = kScreenWidth;      // 320
constexpr int kHeight = kScreenHeight;    // 200
constexpr int kPlayRows = kViewHeight;    // 176: the sprite window

// The sprite pass of the shown image record, in list order, inside the 320x176 window.
void draw_sprite_pass(const Scene& scene, const RenderAssets& a, Canvas& im) {
    for (const SceneSprite& s : scene.game.sprites) {
        if (s.margin_only) continue;
        Cel cel{};
        if (!cel_for(a, s.frame, cel)) continue;
        draw_sprite(s, cel, s.screen_x, s.screen_y, kWidth, kPlayRows, im);
    }
}

// ---- HUD ------------------------------------------------------------------------------------

void draw_hud(const HudStrip& hud, const RenderAssets& a, Canvas& im) {
    for (int y = kHudTop; y < kHudTop + kHudHeight; ++y)
        for (int x = 0; x < kWidth; ++x) im.at(x, y) = 0;
    for (const HudElement& e : hud.elements) {
        for (int y = e.y0; y < e.y1; ++y) {
            if (y < 0 || y >= kHudHeight) continue;
            for (int x = e.x0; x < e.x1; ++x) {
                if (x < 0 || x >= kWidth) continue;
                im.at(x, kHudTop + y) = hud_pixel(a, e.art, e.index, x - e.x, y - e.y);
            }
        }
    }
}

// ---- pictures and text ------------------------------------------------------------------------

const assets::IndexedImage* picture_image(const assets::GameAssets& a, ScreenPicture p) {
    switch (p) {
    case ScreenPicture::Titus: return &a.titus.image;
    case ScreenPicture::Present: return &a.present.picture.image;
    case ScreenPicture::Menu: return &a.menu.image;
    case ScreenPicture::Menu2: return &a.menu2.image;
    case ScreenPicture::Castle: return &a.castle.image;
    case ScreenPicture::TheEnd: return &a.theend.image;
    case ScreenPicture::GameOver: return &a.game_over.image;
    case ScreenPicture::Intro: return &a.intro.image;
    case ScreenPicture::None: break;
    }
    return nullptr;
}

// Rows [y0, y1) of `img` to the canvas at the same place (clipped to both).
void copy_picture_rows(const assets::IndexedImage* img, int y0, int y1, Canvas& im) {
    if (!img) return;
    y1 = std::min({y1, img->height, im.height});
    const int w = std::min(img->width, im.width);
    for (int y = std::max(y0, 0); y < y1; ++y)
        for (int x = 0; x < w; ++x) im.at(x, y) = img->at(x, y);
}

// DrawFontChar of one cell. The glyph number is the character code minus '0', two less again
// above '9' (8-bit arithmetic: the font has no glyphs for ':'..'@'); each glyph is 4 planes x 12
// rows of one byte. Bytes past the font read 0 (no printed character reaches them).
constexpr int kFontGlyphRows = 12;
constexpr unsigned kFontGlyphBytes = 4 * kFontGlyphRows;
// quirk (assets.md 8.1): the font segment's word replaces the two ALLFONTS bytes at 3Dh..3Eh
// (glyph '1', plane 1, rows 1 and 2), low byte first.
constexpr u16 kFontSegmentWordAt = 0x3D;

void draw_text_cell(const ScreenTextCell& cell, const std::vector<u8>& font, u16 segment_word, Canvas& im) {
    u8 glyph = static_cast<u8>(cell.character - '0');
    if (glyph > 9) glyph = static_cast<u8>(glyph - 2);
    const u16 glyph_at = static_cast<u16>(glyph * kFontGlyphBytes);
    for (int row = 0; row < kFontGlyphRows; ++row) {
        const int y = cell.y + row;
        if (y < 0 || y >= im.height) continue;
        u8 planes[4] = {0, 0, 0, 0};
        if (cell.character != ' ') {   // a space clears the cell
            for (unsigned p = 0; p < 4; ++p) {
                const u16 at = static_cast<u16>(glyph_at + p * kFontGlyphRows + static_cast<unsigned>(row));
                u8 b = at < font.size() ? font[at] : u8{0};
                if (at == kFontSegmentWordAt) b = static_cast<u8>(segment_word & 0xFF);
                if (at == kFontSegmentWordAt + 1) b = static_cast<u8>(segment_word >> 8);
                planes[p] = b;
            }
        }
        for (int i = 0; i < 8; ++i) {
            const int x = cell.x + i;
            if (x < 0 || x >= im.width) continue;
            u8 c = 0;
            for (unsigned p = 0; p < 4; ++p) c = static_cast<u8>(c | (((planes[p] >> (7 - i)) & 1) << p));
            im.at(x, y) = c;
        }
    }
}

void draw_ring(const RingView& v, Canvas& im) {
    if (!v.pixels) return;
    const DisplayRingPixels& ring = *v.pixels;
    const int visible = std::min<int>(v.visible_width, kWidth);
    for (int y = 0; y < kHeight; ++y) {
        const u32 base = static_cast<u32>(v.start) * 8u + static_cast<u32>(y) * 320u + v.pel;
        for (int x = 0; x < visible; ++x) im.at(x, y) = ring[(base + static_cast<u32>(x)) % kDisplayRingPixels];
        // columns past the display end show the overscan register (0: DAC entry 0)
    }
}

void draw_game_over_strip(const ScreenScene& sc, const assets::GameAssets& a, Canvas& im) {
    const assets::IndexedImage& pic = a.game_over.image;
    for (int r = 0; r < kPlayRows; ++r) {
        const int s = sc.fine_scroll + r;
        if (s < 200 || s - 200 >= pic.height) continue;   // the cleared block above the picture
        for (int x = 0; x < std::min(pic.width, kWidth); ++x) im.at(x, r) = pic.at(x, s - 200);
    }
}

// The world map as the front end keeps it: MAP.SQZ with the stage marker stamped (a non-zero
// marker pixel replaces the map's; the stamp is width >> 3 bytes wide). 0 outside the map.
u8 world_map_pixel(const RingView& v, const assets::GameAssets& a, int x, int row) {
    const assets::IndexedImage& map = a.world_map.image;
    if (x < 0 || row < 0 || x >= map.width || row >= map.height) return 0;
    if (v.marker_frame < a.sprites.size()) {
        const assets::SpriteFrame& marker = a.sprites[v.marker_frame];
        const int mx = x - v.marker_x, my = row - v.marker_y;
        if (mx >= 0 && mx < (marker.width >> 3) * 8 && my >= 0 && my < marker.height) {
            const u8 s = marker.pixels[static_cast<std::size_t>(my) * marker.width + static_cast<std::size_t>(mx)];
            if (s != 0) return s;
        }
    }
    return map.at(x, row);
}

}  // namespace

bool render_ring_wide(const Scene& scene, const RenderAssets& assets, int width, RingLayers layers, IndexedFrame& out) {
    if (scene.kind != SceneKind::Screen || scene.screen.kind != ScreenKind::Ring || !scene.screen.ring.pixels || !assets.game ||
        width <= kWidth)
        return false;
    const RingView& v = scene.screen.ring;
    const DisplayRingPixels& ring = *v.pixels;
    const int visible = std::min<int>(v.visible_width, kWidth);
    out.resize(width, kHeight);
    out.palette = scene.palette;
    out.blank = scene.blank;
    // The ring pixel shown at the window's top-left.
    const u32 origin = static_cast<u32>(v.start) * 8u + v.pel;
    if (v.screen == RingScreen::WorldMap) {
        // A map column is copied to ring pixel address x + 320 * row, so window pixel (x, y),
        // ring address origin + x + 320 * y, is map pixel (origin - 320 + x, y + 1): the copy of
        // the columns 320 further right has not happened yet when the window gets there.
        const int left = static_cast<int>(origin) - kWidth + visible - width;   // map column of output x = 0
        for (int y = 0; y < kHeight; ++y)
            for (int x = 0; x < width; ++x) {
                // Inside the original window: the ring itself (it starts black and shows what
                // was copied so far); beyond it: the map.
                const int wx = x - (width - visible);
                out.at(x, y) = wx >= 0 ? ring[(origin + static_cast<u32>(y) * 320u + static_cast<u32>(wx)) % kDisplayRingPixels]
                                       : world_map_pixel(v, *assets.game, left + x, y + 1);
            }
        return true;
    }
    // MODE / ENTER CODE. The window shows the ring; beyond it the background is MOTIF.SQZ
    // repeated, in step with the window (RingView::motif_x / motif_y). The ring's own bytes
    // beyond the window are not used: the original leaves stale ones there.
    const assets::IndexedImage& motif = assets.game->motif.image;
    const bool tiles = motif.width >= kMotifPeriodX && motif.height >= kMotifPeriodY;
    const int pad = (width - visible) / 2;
    for (int y = 0; y < kHeight; ++y) {
        const int my = (v.motif_y + y) % kMotifPeriodY;
        for (int x = 0; x < width; ++x) {
            const int wx = x - pad;
            if (wx >= 0 && wx < visible) {
                const u8 c = ring[(origin + static_cast<u32>(y) * 320u + static_cast<u32>(wx)) % kDisplayRingPixels];
                out.at(x, y) = layers == RingLayers::All ? c : static_cast<u8>(c & 3);
            } else {
                const int mx = ((v.motif_x + wx) % kMotifPeriodX + kMotifPeriodX) % kMotifPeriodX;
                out.at(x, y) = tiles ? static_cast<u8>(motif.at(mx, my) & 3) : u8{0};
            }
        }
    }
    return true;
}

void render_screen(const Scene& scene, const RenderAssets& assets, IndexedFrame& out) {
    const ScreenScene& sc = scene.screen;
    const bool screen = scene.kind == SceneKind::Screen;
    out.resize(screen ? sc.width : kWidth, screen ? sc.height : kHeight);
    out.palette = scene.palette;
    out.blank = scene.blank;
    if (!screen || !assets.game) return;
    Canvas im{out.pixels.data(), out.width, out.height};
    const assets::GameAssets& a = *assets.game;
    switch (sc.kind) {
    case ScreenKind::Black: break;
    case ScreenKind::Picture:
        copy_picture_rows(picture_image(a, sc.picture), 0, kHeight, im);
        if (sc.present_logo) copy_picture_rows(&a.present.logo, 0, a.present.logo.height, im);
        break;
    case ScreenKind::TextPage:
        for (u16 i = 0; i < sc.text_count && i < kMaxScreenTextCells; ++i) draw_text_cell(sc.text[i], a.font.raw, sc.font_segment_word, im);
        break;
    case ScreenKind::Ring: draw_ring(sc.ring, im); break;
    case ScreenKind::IntroScene:
        copy_picture_rows(picture_image(a, sc.picture), 0, kHeight, im);
        draw_sprite_pass(scene, assets, im);
        break;
    case ScreenKind::GameOver:
        draw_game_over_strip(sc, a, im);
        draw_sprite_pass(scene, assets, im);
        draw_hud(scene.game.hud, assets, im);
        break;
    case ScreenKind::IntroPicture: copy_picture_rows(picture_image(a, sc.picture), 0, sc.height, im); break;
    }
}

}  // namespace pre2::render
