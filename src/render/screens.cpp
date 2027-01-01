// Draw each screen from its picture, text, sprites and scroll position.
#include "render/screens.hpp"

#include <algorithm>
#include <string_view>
#include <vector>

#include "game/captions.hpp"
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
        if (!paint_packed_sprite(a, s, cel, s.screen_x, s.screen_y, kPlayRows, im))
            draw_sprite(s, cel, s.screen_x, s.screen_y, kWidth, kPlayRows, im);
    }
}

// ---- HUD ------------------------------------------------------------------------------------

void draw_hud(const HudStrip& hud, const RenderAssets& a, Canvas& im) {
    for (int y = kHudTop; y < kHudTop + kHudHeight; ++y)
        for (int x = 0; x < kWidth; ++x) im.at(x, y) = 0;
    for (const HudElement& e : hud.elements) {
        const int w = HudStrip::art_width(e.art), h = HudStrip::art_height(e.art);
        const auto* art = im.replacement(hud_key(e.art, e.index), w, h);
        for (int y = e.y0; y < e.y1; ++y) {
            if (y < 0 || y >= kHudHeight) continue;
            for (int x = e.x0; x < e.x1; ++x) {
                if (x < 0 || x >= kWidth) continue;
                im.at(x, kHudTop + y) = hud_pixel(a, e.art, e.index, x - e.x, y - e.y);
                if (art) im.pack->put((kHudTop + y) * im.width + x, *art, x - e.x, y - e.y, w, h);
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

void copy_picture(const assets::IndexedImage* img, int rows, IndexedFrame& out, int top = 0) {
    if (!img || !img->width || !img->height || !rows) return;
    const int height = std::min(out.height, rows);
    def::stamp({std::span(out.pixels).first(std::size_t(height) * out.width), out.width, height},
                      0, top, {img->pixels, img->width, img->height});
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

int repeat(i32 n, int period) {
    const int r = n % period;
    return r < 0 ? r + period : r;
}

void draw_world_map(const ScrollView& v, const assets::GameAssets& a, int left, int width, Canvas& out) {
    const assets::IndexedImage& map = a.world_map.image;
    const int first = std::max(0, -left), last = std::min(width, map.width - left);
    if (last <= first) return;
    // The map's first displayed row is row 1 of the source.
    const int rows = std::min(out.height, map.height - 1);
    const auto* art = out.replacement(kWorldMapKey, map.width, map.height);
    for (int y = 0; y < rows; ++y) {
        const int row = y * out.width;
        const int source = (y + 1) * map.width + left + first;
        std::copy_n(map.pixels.data() + source, last - first, out.px + row + first);
        if (art) {
            for (int x = first; x < last; ++x)
                out.pack->put(row + x, *art, x + left, y + 1, map.width, map.height);
        }
    }
    if (v.marker_frame >= a.sprites.size()) return;
    const auto& marker = a.sprites[v.marker_frame];
    const auto* replacement = out.replacement(v.marker_frame, marker.width, marker.height);
    const int mx = v.marker_x - left, my = v.marker_y - 1;
    for (int y = std::max(0, my); y < std::min(rows, my + marker.height); ++y)
        for (int x = std::max(first, mx); x < std::min(last, mx + (marker.width & ~7)); ++x) {
            if (replacement) {
                out.pack->put(y * out.width + x, *replacement, x - mx, y - my, marker.width, marker.height);
            } else if (const u8 ink = marker.pixels[(y - my) * marker.width + x - mx]) {
                out.at(x, y) = ink;
            }
        }
}

struct CaptionSeam {
    int x = 0;
    int y = -1;
};

// One row of a glyph may lose its right-hand pixels as the seam crosses it.
// The seam changes horizontal position five times in its vertical cycle.
CaptionSeam caption_seam(const ScrollView& view) {
    constexpr CaptionSeam seams[] = {{0, 0}, {256, 204}, {192, 409}, {128, 614}, {64, 819}};
    const int left = repeat(view.x, kMotifPeriodX);
    const i32 top = view.y + (view.x - left) / kMotifPeriodX;
    for (const CaptionSeam seam : seams) {
        const int x = seam.x - left;
        const int y = repeat(seam.y - top - (x < 0 ? 1 : 0), 1024);
        if (y < kHeight) return {repeat(x, kMotifPeriodX), y};
    }
    return {};
}

void draw_caption(const assets::GameAssets& art, CaptionSeam seam, int align, std::string_view text,
                  int x, int y, int spacing, int left, Canvas& out) {
    for (const char c : text) {
        if (c != ' ') {
            const unsigned glyph = caption_glyph(c);
            const auto* image = out.replacement(caption_key(glyph), 16, 12);
            for (int row = 0; row < 12; ++row) {
                const int glyph_left = x - (x + align) % 8;
                const int end = row + y == seam.y && glyph_left < seam.x ? std::min(16, seam.x - x) : 16;
                for (int pixel = 0; pixel < end && x + pixel < kClassicScrollWidth; ++pixel) {
                    if (image) out.pack->put((y + row) * out.width + left + x + pixel, *image, pixel, row, 16, 12);
                    else out.at(left + x + pixel, y + row) |= caption_pixel(art, glyph, pixel, row);
                }
            }
        }
        x += spacing;
    }
}

u8 motif_bottom_pixel(const ScrollView& v, const assets::IndexedImage& motif, int x) {
    if (v.bottom == MotifBottom::OriginalRow) return motif.at(x, kMotifPeriodY);
    if (v.bottom == MotifBottom::WaveCrest) {
        const int across_crest = repeat(x - v.crest_x, kMotifPeriodX);
        if (across_crest >= 8) {
            const int displaced_row = v.y - (across_crest < 272 ? 6 : 5);
            return motif.at((x + 64) % kMotifPeriodX, repeat(displaced_row, kMotifPeriodY));
        }
    }
    return motif.at(x, repeat(v.y, kMotifPeriodY));
}

void draw_scroll(const ScrollView& v, const assets::GameAssets& art, ScrollLayers layers, Canvas& out,
                 int width, int map_offset = 0) {
    const bool wide = width > kWidth;
    if (v.screen == ScrollScreen::WorldMap) {
        const int columns = wide ? width : kClassicScrollWidth;
        draw_world_map(v, art, v.x - kWidth + kClassicScrollWidth - columns + map_offset,
                       columns + out.width - width, out);
        return;
    }
    const assets::IndexedImage& motif = art.motif.image;
    const int left = wide ? (out.width - kClassicScrollWidth) / 2 : 0;
    const int columns = wide ? width : kClassicScrollWidth;
    if (motif.width >= kMotifPeriodX && motif.height > kMotifPeriodY) {
        for (int y = 0; y < kHeight; ++y) {
            const int my = repeat(v.y + y, kMotifPeriodY);
            int mx = repeat(v.x - left, kMotifPeriodX);
            for (int x = 0; x < columns; ++x) {
                const bool bottom = y == kHeight - 1 && x >= left && x < left + kClassicScrollWidth;
                out.at(x, y) = static_cast<u8>((bottom ? motif_bottom_pixel(v, motif, mx) : motif.at(mx, my)) & 3);
                if (++mx == kMotifPeriodX) mx = 0;
            }
        }
    }
    if (layers == ScrollLayers::Background || !v.caption_visible) return;
    const CaptionSeam seam = caption_seam(v);
    const int align = repeat(v.x, 8);
    scroll_captions(v, [&](std::string_view text, int x, int y, int advance, std::string_view) {
        draw_caption(art, seam, align, text, x, y, advance, left, out);
    });
}

}  // namespace

u8 caption_pixel(const assets::GameAssets& art, unsigned glyph, int x, int y) {
    constexpr unsigned kFontOrigin = 0x1FE0;
    constexpr unsigned kGlyphSize = 64;
    constexpr unsigned kSecondColour = 32;
    const unsigned at = kFontOrigin + glyph * kGlyphSize + (y + 2) * 2 + x / 8;
    const unsigned bit = 7 - x % 8;
    const auto ink = [&](unsigned index) { return index < art.font.raw.size() ? art.font.raw[index] : u8{0}; };
    return static_cast<u8>(((ink(at) >> bit) & 1) * 4 + ((ink(at + kSecondColour) >> bit) & 1) * 8);
}

void credits_cell(const ScreenTextCell& cell, const std::vector<u8>& font, u16 font_word, Canvas& im) {
    draw_text_cell(cell, font, font_word, im);
    if (const auto* art = im.replacement(credits_key(cell.character), 8, kFontGlyphRows))
        im.paint(*art, cell.x, cell.y, 8, kFontGlyphRows, im.height);
}

bool render_scroll(const Scene& scene, const RenderAssets& assets, int width, ScrollLayers layers,
                   IndexedFrame& out, PackRaster* pack, int map_offset, bool map_extra_column) {
    if (scene.kind != SceneKind::Screen || scene.screen.kind != ScreenKind::Scroll || !assets.game)
        return false;
    out.resize(width + map_extra_column, kHeight);
    out.palette = scene.palette;
    out.blank = scene.blank;
    Canvas canvas{out.pixels.data(), out.width, out.height};
    if (pack && pack->pack && !scene.blank) {
        pack->reset(out.pixels.size());
        canvas.pack = pack;
    }
    draw_scroll(scene.screen.scroll, *assets.game, layers, canvas, width, map_offset);
    return true;
}

void render_screen(const Scene& scene, const RenderAssets& assets, IndexedFrame& out, PackRaster* pack, bool hud) {
    const ScreenScene& sc = scene.screen;
    const bool screen = scene.kind == SceneKind::Screen;
    out.resize(screen ? sc.width : kWidth, screen ? sc.height : kHeight);
    out.palette = scene.palette;
    out.blank = scene.blank;
    if (!screen || !assets.game) return;
    Canvas im{out.pixels.data(), out.width, out.height};
    if (pack && pack->pack && !scene.blank) {
        pack->reset(out.pixels.size());
        im.pack = pack;
    }
    const assets::GameAssets& a = *assets.game;
    switch (sc.kind) {
    case ScreenKind::Black: break;
    case ScreenKind::Picture:
        copy_picture(picture_image(a, sc.picture), kHeight, out);
        if (sc.present_logo) copy_picture(&a.present.logo, a.present.logo.height, out);
        break;
    case ScreenKind::TextPage:
        for (u16 i = 0; i < sc.text_count && i < kMaxScreenTextCells; ++i) credits_cell(sc.text[i], a.font.raw, sc.font_segment_word, im);
        break;
    case ScreenKind::Scroll: draw_scroll(sc.scroll, a, ScrollLayers::All, im, im.width); break;
    case ScreenKind::IntroScene:
        copy_picture(picture_image(a, sc.picture), kHeight, out);
        draw_sprite_pass(scene, assets, im);
        break;
    case ScreenKind::GameOver:
        copy_picture(&a.game_over.image, kPlayRows, out, 200 - sc.fine_scroll);
        draw_sprite_pass(scene, assets, im);
        if (hud) draw_hud(scene.game.hud, assets, im);
        break;
    case ScreenKind::IntroPicture: copy_picture(picture_image(a, sc.picture), sc.height, out); break;
    }
}

}  // namespace pre2::render
