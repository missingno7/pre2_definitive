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
// The sprite blitter and the HUD art lookup are copies of render/faithful.cpp's (anonymous
// there; same algorithm, constants and quirks: the original's byte-mask blitter of
// DrawSpriteObjects and the HUD art offsets of c/level.c). A shared render/blit.hpp would remove
// the copy (reported).
#include "render/screens.hpp"

#include <algorithm>
#include <vector>

namespace pre2::render {

namespace {

constexpr int kWidth = kScreenWidth;      // 320
constexpr int kHeight = kScreenHeight;    // 200
constexpr int kPlayRows = kViewHeight;    // 176: the sprite window

// ALLFONTS.SQZ offsets of the HUD art (c/level.c HUD_STRIP_SRC, HUD_BONUS_SRC, HUD_GLYPH_BASE,
// HUD_DIGIT_BASE).
constexpr unsigned kHudStripAt = 0x7B0, kHudBonusAt = 0x7D1, kHudGlyphAt = 0x1610, kHudDigitAt = 0x1C70;

struct Canvas {
    u8* px;
    int width;
    int height;
    u8& at(int x, int y) { return px[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)]; }
};

int divfloor(int x, int d) { return x >= 0 ? x / d : -((-x + d - 1) / d); }
u8 reverse8(u8 b) {
    b = static_cast<u8>((b >> 4) | (b << 4));
    b = static_cast<u8>(((b & 0xCC) >> 2) | ((b & 0x33) << 2));
    return static_cast<u8>(((b & 0xAA) >> 1) | ((b & 0x55) << 1));
}
u8 rotate8(u8 b, unsigned n) { return static_cast<u8>((b >> n) | (b << ((8 - n) & 7))); }

// ---- sprites (copy of render/faithful.cpp: enh_render.c bits / pass / sprite) -----------------------

struct Cel {
    const SpriteSource* source;
    std::size_t frame;
    int w, h, row;
    u8 byte(u16 off) const { return source->byte(frame, off); }
};

void bits(Canvas& im, int w, int h, int bx, int y, u8 mask, u8 colour, bool clear) {
    if (y < 0 || y >= h) return;
    for (int i = 0; i < 8; ++i) {
        if (!(mask & (0x80 >> i)) || bx + i < 0 || bx + i >= w) continue;
        u8& p = im.at(bx + i, y);
        p = clear ? static_cast<u8>(p & ~colour) : static_cast<u8>(p | colour);
    }
}

u16 advance(u16 src, bool mirror, int n) { return static_cast<u16>(src + (mirror ? -n : n)); }

u16 pass(const Cel& c, u16 src, bool mirror, int xs, int bx, int top, int vis, int rows, int left, int right,
         bool clip, bool clear, u8 colour, Canvas& im, int w, int h) {
    const u8 ch = static_cast<u8>(0xFFu << xs), low = static_cast<u8>(~ch);
    for (int y = 0; y < rows; ++y) {
        int d = bx, n = vis;
        u8 carry = 0, b = 0;
        if (!clip && !xs) {
            for (int x = 0; x < vis; ++x) {
                b = c.byte(src);
                src = advance(src, mirror, 1);
                bits(im, w, h, d, top + y, mirror ? reverse8(b) : b, colour, clear);
                d += 8;
            }
        } else {
            if (clip && left) {
                src = advance(src, mirror, left - 1);
                b = c.byte(src);
                src = advance(src, mirror, 1);
                if (mirror) b = reverse8(b);
                carry = static_cast<u8>(b & low);
            } else {
                b = c.byte(src);
                src = advance(src, mirror, 1);
                if (mirror) b = reverse8(b);
                bits(im, w, h, d, top + y, rotate8(static_cast<u8>(b & ch), static_cast<unsigned>(xs)), colour, clear);
                d += 8;
                carry = static_cast<u8>(b & low);
                --n;
            }
            while (n-- > 0) {
                b = c.byte(src);
                src = advance(src, mirror, 1);
                if (mirror) b = reverse8(b);
                bits(im, w, h, d, top + y, rotate8(static_cast<u8>((b & ch) | carry), static_cast<unsigned>(xs)), colour, clear);
                d += 8;
                carry = static_cast<u8>(b & low);
            }
            bits(im, w, h, d, top + y, clip && !left ? u8{0} : rotate8(carry, static_cast<unsigned>(xs)), colour, clear);
        }
        if (mirror) src = static_cast<u16>(src + (clip ? c.row + c.row - right : 2 * vis));
        else if (clip) src = static_cast<u16>(src + right);
    }
    return src;
}

void draw_sprite(const SceneSprite& s, const Cel& c, int x, int y, int w, int h, Canvas& im) {
    if (!c.row || !c.h || x >= w || x + c.w < 0 || y >= h || y + c.h <= 0) return;
    int rows = c.h, skip = 0, src = 0, vis = c.row, left = 0, right = 0;
    const int rb = c.row;
    bool clip = false;
    if (y < 0) {
        rows += y;
        src = -y * rb;
        skip = src;
        y = 0;
    }
    if (y + rows > h) {
        skip += (y + rows - h) * rb;
        rows = h - y;
    }
    int bx = divfloor(x, 8) * 8;
    const int xs = x - bx;
    if (x < 0) {
        left = -divfloor(x, 8);
        vis -= left;
        clip = true;
        bx = 0;
    } else if (bx / 8 + vis >= (w + 7) / 8) {
        right = bx / 8 + vis - (w + 7) / 8;
        vis -= right;
        clip = true;
    }
    if (vis < 0 || rows <= 0) return;
    if (s.mirror) src += rb - 1;
    u16 at = static_cast<u16>(src);
    const int mode = static_cast<int>(s.pass);
    if (mode != 2 || clip) at = pass(c, at, s.mirror, xs, bx, y, vis, rows, left, right, clip, true, 15, im, w, h);
    if (mode) {
        if (mode == 2) at = static_cast<u16>(at - skip);
        const int passes = mode == 2 && !clip ? 1 : 4;
        for (int p = 0; p < passes; ++p) {
            at = static_cast<u16>(at + skip);
            at = pass(c, at, s.mirror, xs, bx, y, vis, rows, left, right, clip, false,
                      mode == 2 ? u8{15} : static_cast<u8>(1u << p), im, w, h);
        }
    }
}

bool cel_for(const RenderAssets& a, u16 frame, Cel& out) {
    if (!a.sprites || frame >= a.sprites->frame_count()) return false;
    out.source = a.sprites;
    out.frame = frame;
    out.w = a.sprites->width(frame);
    out.h = a.sprites->height(frame);
    out.row = a.sprites->row_bytes(frame);
    return true;
}

// The sprite pass of the shown image record, in list order, inside the 320x176 window.
void draw_sprite_pass(const Scene& scene, const RenderAssets& a, Canvas& im) {
    for (const SceneSprite& s : scene.game.sprites) {
        if (s.margin_only) continue;
        Cel cel{};
        if (!cel_for(a, s.frame, cel)) continue;
        draw_sprite(s, cel, s.screen_x, s.screen_y, kWidth, kPlayRows, im);
    }
}

// ---- HUD art (copy of render/faithful.cpp hud_pixel / draw_hud) ----------------------------------

u8 hud_pixel(const RenderAssets& a, HudArt art, u8 index, int x, int y) {
    if (art == HudArt::Clear || x < 0 || y < 0) return 0;
    unsigned at = 0, stride = 0, rows = 0;
    bool sprite = false;
    std::size_t frame = 0;
    switch (art) {
    case HudArt::Background: at = kHudStripAt; stride = 40; rows = 23; break;
    case HudArt::BonusBox: at = kHudBonusAt; stride = 40; rows = 23; break;
    case HudArt::Glyph: at = kHudGlyphAt + index * 96u; stride = 2; rows = 12; break;
    case HudArt::Digit: at = kHudDigitAt + index * 88u; stride = 2; rows = 11; break;
    case HudArt::SpriteGlyph:
        frame = static_cast<u16>(0xF1 + static_cast<i8>(index));
        if (!a.sprites || frame >= a.sprites->frame_count()) return 0;
        sprite = true;
        at = 22;
        stride = 2;
        rows = 11;
        break;
    case HudArt::Clear: return 0;
    }
    const std::vector<u8>& raw = a.game->font.raw;
    u8 c = 0;
    for (unsigned p = 0; p < 4; ++p) {
        const u16 off = static_cast<u16>(at + p * stride * rows + static_cast<unsigned>(y) * stride + static_cast<unsigned>(x) / 8);
        const u8 b = sprite ? a.sprites->byte(frame, off) : (off < raw.size() ? raw[off] : u8{0});
        c = static_cast<u8>(c | (((b >> (7 - x % 8)) & 1) << p));
    }
    return c;
}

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

// DrawFontChar of one cell: g = c - 30h, 2 less again above 9 (8-bit); 30h bytes per glyph: 4
// planes x 12 rows. Bytes past the font read 0 (no printed character reaches them).
void draw_text_cell(const ScreenTextCell& cell, const std::vector<u8>& raw, u16 segment_word, Canvas& im) {
    u8 g = static_cast<u8>(cell.ch - 0x30);
    if (g > 9) g = static_cast<u8>(g - 2);
    const u16 si = static_cast<u16>(g * 0x30u);
    for (int row = 0; row < 12; ++row) {
        const int y = cell.y + row;
        if (y < 0 || y >= im.height) continue;
        u8 planes[4] = {0, 0, 0, 0};
        if (cell.ch != 0x20) {   // a space clears the cell
            for (unsigned p = 0; p < 4; ++p) {
                const u16 off = static_cast<u16>(si + p * 12u + static_cast<unsigned>(row));
                u8 b = off < raw.size() ? raw[off] : u8{0};
                if (off == 0x3D) b = lo8(segment_word);   // quirk: assets.md 8.1
                if (off == 0x3E) b = hi8(segment_word);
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
        if (s < 200 || s - 200 >= pic.height) continue;   // the cleared block at 3F40h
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
