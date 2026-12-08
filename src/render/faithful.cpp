// Port of pre2_recon native/enh_render.c (commit 314aa21537ec5cef08722405405d7ef663025fdd): the
// semantic gameplay renderer that equals the faithful picture at 320x200 (22,842 gameplay
// frames, 0 differing pixels in the reconstruction's tests). Same algorithm, constants and
// quirks: the sprite pass is the original's byte-mask blitter (blink clear, flash, shifted carry
// fringe, clipped-flash clear + four white passes, mirrored traversal, 16-bit source wrap),
// foreground tiles ignore ShakeRows, dots OR colours. Differences: input is the native Scene;
// the destructive transition pages (iris, staggered blocks, column reveal) are regenerated from
// the Scene's transition data instead of the capture's retained interval sets (the iris span
// walk is native/enh_capture.c + c/render.c RunIrisClose/BlackoutSpan); a presentation camera
// with a fraction, placed by one rounding (faithful.hpp present_round, raster_camera); the free
// camera's rules (GameplayRenderOptions::free_camera).
#include "render/faithful.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "render/regions.hpp"
#include "render/screens.hpp"

namespace pre2::render {

namespace {

constexpr int kPlayRows = kViewHeight;   // 176
// The flake field's rows: UpdateWindAndFlakes wraps its byte offsets at 1B58h = 7000 = 175 rows
// of 40 bytes, so the field is periodic with 175 rows (its second rows reach row 175).
constexpr int kFlakeRows = 175;

// SineTable / CosineTable (MODULE1 DATA ds:6F90 / ds:7090), the 65 entries RunIrisClose reads.
constexpr u8 kIrisSine[65] = {
    0x00, 0x01, 0x03, 0x04, 0x06, 0x07, 0x09, 0x0A, 0x0C, 0x0E, 0x0F, 0x11, 0x12, 0x14, 0x15, 0x17,
    0x18, 0x19, 0x1B, 0x1C, 0x1E, 0x1F, 0x20, 0x22, 0x23, 0x24, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2C,
    0x2D, 0x2E, 0x2F, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x36, 0x37, 0x38, 0x39, 0x39, 0x3A,
    0x3B, 0x3B, 0x3C, 0x3C, 0x3D, 0x3D, 0x3E, 0x3E, 0x3E, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F,
    0x40};
constexpr u8 kIrisCosine[65] = {
    0x40, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3E, 0x3E, 0x3E, 0x3D, 0x3D, 0x3C, 0x3C, 0x3B,
    0x3B, 0x3A, 0x39, 0x39, 0x38, 0x37, 0x36, 0x36, 0x35, 0x34, 0x33, 0x32, 0x31, 0x30, 0x2F, 0x2E,
    0x2D, 0x2C, 0x2A, 0x29, 0x28, 0x27, 0x26, 0x24, 0x23, 0x22, 0x20, 0x1F, 0x1E, 0x1C, 0x1B, 0x19,
    0x18, 0x17, 0x15, 0x14, 0x12, 0x11, 0x0F, 0x0E, 0x0C, 0x0A, 0x09, 0x07, 0x06, 0x04, 0x03, 0x01,
    0x00};

// Levels whose 320x200 backdrop joins seamlessly at its left/right edges (enh_capture_level's
// audited table): they repeat with period 320 beyond the original aperture.
constexpr bool kSeamlessBackdrop[16] = {true, true, true, false, false, false, false, true,
                                        true, true, false, false, false, false, true, false};

// ALLFONTS.SQZ offsets of the HUD art (c/level.c HUD_STRIP_SRC, HUD_BONUS_SRC, HUD_GLYPH_BASE,
// HUD_DIGIT_BASE).
constexpr unsigned kHudStripAt = 0x7B0, kHudBonusAt = 0x7D1, kHudGlyphAt = 0x1610, kHudDigitAt = 0x1C70;

int divfloor(int x, int d) { return x >= 0 ? x / d : -((-x + d - 1) / d); }
u8 reverse8(u8 b) {
    b = static_cast<u8>((b >> 4) | (b << 4));
    b = static_cast<u8>(((b & 0xCC) >> 2) | ((b & 0x33) << 2));
    return static_cast<u8>(((b & 0xAA) >> 1) | ((b & 0x55) << 1));
}
u8 rotate8(u8 b, unsigned n) { return static_cast<u8>((b >> n) | (b << ((8 - n) & 7))); }

// The image being drawn: `width` x 200 indices.
struct Canvas {
    u8* px;
    int width;
    int height;
    u8& at(int x, int y) { return px[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)]; }
    void fill_rows(int y0, int y1, int x0, int x1) {
        y0 = std::max(y0, 0);
        y1 = std::min(y1, height);
        x0 = std::max(x0, 0);
        x1 = std::min(x1, width);
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) at(x, y) = 0;
    }
};

// ---- sprites (enh_render.c bits / pass / sprite) -------------------------------------------------

struct Cel {
    const SpriteSource* source;
    std::size_t frame;
    int w, h, row;
    u8 byte(u16 off) const { return source->byte(frame, off); }
};

// One mask byte at byte column bx: clear ANDs out `colour`, otherwise ORs it in.
void bits(Canvas& im, int w, int h, int bx, int y, u8 mask, u8 colour, bool clear) {
    if (y < 0 || y >= h) return;
    for (int i = 0; i < 8; ++i) {
        if (!(mask & (0x80 >> i)) || bx + i < 0 || bx + i >= w) continue;
        u8& p = im.at(bx + i, y);
        p = clear ? static_cast<u8>(p & ~colour) : static_cast<u8>(p | colour);
    }
}

u16 advance(u16 src, bool mirror, int n) { return static_cast<u16>(src + (mirror ? -n : n)); }

// One mask/colour pass over the visible rows (DrawSpriteStraight / DrawSpriteMirrored).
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
            // Right clipping suppresses the carry write; a left-only clip keeps it.
            bits(im, w, h, d, top + y, clip && !left ? u8{0} : rotate8(carry, static_cast<unsigned>(xs)), colour, clear);
        }
        if (mirror) src = static_cast<u16>(src + (clip ? c.row + c.row - right : 2 * vis));
        else if (clip) src = static_cast<u16>(src + right);
    }
    return src;
}

// draw_object's clipping and the pass sequence for one sprite with its top-left at (x, y);
// w x h is the drawable area (the play field rows).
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
    } else if (bx / 8 + vis >= (w + 7) / 8) {   // equality at the right byte edge selects clipping
        right = bx / 8 + vis - (w + 7) / 8;
        vis -= right;
        clip = true;
    }
    if (vis < 0 || rows <= 0) return;   // a left clip can leave zero whole bytes and still draw the carry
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

// ---- backdrop, tiles, foreground --------------------------------------------------------------

u8 backdrop(const assets::LevelAssets& level, int x, int y, int w, BackdropPolicy mode) {
    const assets::IndexedImage& b = level.backdrop;
    if (y < 0 || y >= 200 || b.width != 320 || b.height < 200) return 0;
    int sx = x - (w - 320) / 2;
    const int id = level.info.id;
    if (id >= 0 && id < 16 && kSeamlessBackdrop[id]) {
        sx %= 320;
        if (sx < 0) sx += 320;
    } else if (mode == BackdropPolicy::Stretch) {
        sx = static_cast<int>(static_cast<i64>(x) * 320 / w);
    } else if (mode == BackdropPolicy::Mirror) {
        sx %= 640;
        if (sx < 0) sx += 640;
        if (sx >= 320) sx = 639 - sx;
    }
    if (sx < 0 || sx >= 320) return 0;
    return b.at(sx, y);
}

const assets::Tile16* front_graphic(const RenderAssets& a, u8 tile) {
    // DrawForegroundTile: the graphic offset is TileForegroundGraphic << 7 in a 16-bit register.
    const unsigned g = static_cast<unsigned>(a.level->file.tile_props.foreground_graphic[tile]) & 0x1FFu;
    const auto& tiles = a.game->front_tiles.tiles;
    return g < tiles.size() ? &tiles[g] : nullptr;
}

// One foreground graphic with its top-left at (ox, oy), colour 0 transparent. `exclude` (world
// rectangle of the simulation window) skips pixels the original window already covers.
struct ExcludeRect {
    bool active;
    int x0, y0, x1, y1;
};
void front_tile(const assets::Tile16* g, int ox, int oy, int w, int h, Canvas& im, const ExcludeRect& exclude, int cx, int cy) {
    if (!g) return;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            const int px = ox + x, py = oy + y;
            if (px < 0 || px >= w || py < 0 || py >= h) continue;
            if (exclude.active && px + cx >= exclude.x0 && px + cx < exclude.x1 && py + cy >= exclude.y0 && py + cy < exclude.y1) continue;
            const u8 c = g->pixels[static_cast<std::size_t>(y * 16 + x)];
            if (c) im.at(px, py) = c;
        }
    }
}

// A recorded DrawForegroundTile request in the original 320-column image: the routine gates
// only the destination offset (inside rows 0..159 of the page), not the column, so a cell right
// of column 19 (DrawForegroundOverSprites' di-2 / di-1 neighbours of a sprite near the right
// edge) is written at byte offset row*640 + col*2 and lands in the following scan lines
// (recon c/render.c DrawForegroundTile). Pixels go to the linear position (oy + y) * 320 + ox + x
// of the play field; rows past it are not modelled (the gate keeps a tile's first row above 160,
// so only a cell 8+ columns past the edge in the last tile row could reach the HUD strip).
void front_tile_linear(const assets::Tile16* g, int ox, int oy, int h, Canvas& im) {
    if (!g) return;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            const long p = static_cast<long>(oy + y) * kScreenWidth + ox + x;
            if (p < 0 || p >= static_cast<long>(h) * kScreenWidth) continue;
            const u8 c = g->pixels[static_cast<std::size_t>(y * 16 + x)];
            if (c) im.at(static_cast<int>(p % kScreenWidth), static_cast<int>(p / kScreenWidth)) = c;
        }
    }
}

// ---- HUD art ----------------------------------------------------------------------------------

// Pixel (x, y) of an opaque HUD art draw, relative to its origin (enh_render.c hud_pixel).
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
        // BlitHudSpriteGlyph: frame F1h + (i8)index, its colour planes from byte 16h on.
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

// Where a field's 320 columns go in a `w`-wide output (enh_render.c hud / hud_field_offset).
int hud_offset(HudLayout layout, HudField field, int w) {
    switch (layout) {
    case HudLayout::Left: return 0;
    case HudLayout::Right: return w - kScreenWidth;
    case HudLayout::Anchored:
        if (field == HudField::Lives) return 0;
        if (field == HudField::Energy || field == HudField::Bonus) return w - kScreenWidth;
        return (w - kScreenWidth) / 2;
    default: return (w - kScreenWidth) / 2;
    }
}

void paint_hud_art(const HudElement& e, const RenderAssets& a, int x0, int x1, int top, int ox, Canvas& im) {
    for (int y = e.y0; y < e.y1; ++y) {
        if (y < 0 || y >= kHudHeight || top + y >= im.height) continue;
        for (int x = x0; x < x1; ++x) {
            if (x + ox < 0 || x + ox >= im.width) continue;
            im.at(x + ox, top + y) = hud_pixel(a, e.art, e.index, x - e.x, y - e.y);
        }
    }
}

// The HUD strip at rows top..top+23 (enh_render.c hud). Each element moves with its field; the
// background art is split at the field boundaries, so a field carries its own labels and icons
// (columns that equal the plain frame pattern draw the same pixels either way). Columns that
// no field covers show the frame pattern (art column 1) where the background art was drawn.
// At 320 columns every offset is 0 and this is the original strip.
void draw_hud(const HudStrip& hud, const RenderAssets& a, int top, HudLayout layout, Canvas& im) {
    const int w = im.width;
    im.fill_rows(top, top + kHudHeight, 0, w);
    int offset[4];
    for (int f = 0; f < 4; ++f) offset[f] = hud_offset(layout, static_cast<HudField>(f), w);
    bool frame = false;
    for (const HudElement& e : hud.elements) frame = frame || e.art == HudArt::Background;
    if (frame && w != kScreenWidth) {
        for (int x = 0; x < w; ++x) {
            bool covered = false;
            for (int f = 0; f < 4 && !covered; ++f)
                covered = x - offset[f] >= kHudFieldX[static_cast<std::size_t>(f)] && x - offset[f] < kHudFieldX[static_cast<std::size_t>(f + 1)];
            if (covered) continue;
            for (int y = 0; y < kHudHeight - 1 && top + y < im.height; ++y) im.at(x, top + y) = hud_pixel(a, HudArt::Background, 0, 1, y);
        }
    }
    for (const HudElement& e : hud.elements) {
        if (e.art == HudArt::Clear && e.x0 == 0 && e.x1 == kScreenWidth) {
            im.fill_rows(top + e.y0, top + e.y1, 0, w);   // a full-row clear covers the gaps too
        } else if (e.art == HudArt::Background) {
            for (int f = 0; f < 4; ++f)
                paint_hud_art(e, a, std::max<int>(e.x0, kHudFieldX[static_cast<std::size_t>(f)]),
                              std::min<int>(e.x1, kHudFieldX[static_cast<std::size_t>(f + 1)]), top, offset[f], im);
        } else {
            paint_hud_art(e, a, e.x0, e.x1, top, hud_offset(layout, e.field, w), im);
        }
    }
}

void draw_panel(const GameplayScene& g, const RenderAssets& a, int ox, int oy, Canvas& im) {
    for (const PanelGlyph& p : g.panel) {
        const int w = HudStrip::art_width(p.art), h = HudStrip::art_height(p.art);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const int px = p.x + x + ox, py = p.y + y + oy;
                if (px < 0 || px >= im.width || py < 0 || py >= im.height) continue;
                im.at(px, py) = hud_pixel(a, p.art, p.index, x, y);
            }
        }
    }
}

// ---- the play field ---------------------------------------------------------------------------

// The world-to-screen transform of one picture.
struct View {
    double cam_x = 0, cam_y = 0;   // the camera anchors are placed against (free camera: the shake taken out)
    int cx = 0, cy = 0;            // the tile raster's camera (gameplay_raster): world pixel at the play field's top-left
    bool free = false;             // GameplayRenderOptions::free_camera in force
    int w = 0, ph = 0;             // output width, play field rows
};

View make_view(const GameplayScene& g, const GameplayRenderOptions& o, int w, int ph) {
    View v;
    const RasterOrigin r = gameplay_raster(g, o);
    v.cx = r.x;
    v.cy = r.y;
    v.free = o.camera_set && o.free_camera;
    v.cam_x = o.camera_set ? o.camera_x : r.x;
    v.cam_y = o.camera_set ? (v.free ? o.camera_y - g.shake_rows : o.camera_y) : r.y;
    v.w = w;
    v.ph = ph;
    return v;
}

// A flake dot under a free camera: the flake field is a screen-space field (320 columns, 175
// rows, periodic in both: UpdateWindAndFlakes wraps its offsets at whole rows), so it covers the
// whole play field, its columns in phase with the simulation's window centred in the output.
void draw_flake_tiled(const GameplayScene& g, const SceneDot& d, const View& v, Canvas& im) {
    const int phase = (v.w - std::max<int>(g.view_width, kViewWidth)) / 2;
    const int x0 = ((d.x + phase) % kViewWidth + kViewWidth) % kViewWidth;
    const int y0 = (d.y % kFlakeRows + kFlakeRows) % kFlakeRows;
    for (int y = y0; y < v.ph; y += kFlakeRows)
        for (int x = x0; x < v.w; x += kViewWidth) im.at(x, y) = static_cast<u8>(im.at(x, y) | d.or_colour);
}

// The points plotted before sprite `before` (== the regular sprite count: after the foreground).
// Particles and fireflies are world points: their window coordinates move by the original
// image's place (dx, dy).
void draw_dots(const GameplayScene& g, std::size_t before, int dx, int dy, const View& v, Canvas& im) {
    const int w = v.w, h = v.ph;
    for (const SceneDot& d : g.dots) {
        if (d.before_sprite != before) continue;
        if (v.free && d.kind == DotKind::Flake) {
            draw_flake_tiled(g, d, v, im);
            continue;
        }
        // A margin point never lands in the simulation's window (under a free camera the window
        // has no place of its own: drawn wherever it is).
        if (!v.free && d.margin_only && d.x >= 0 && d.x < g.view_width && d.y >= 0 && d.y < g.view_height) continue;
        // The flake field is the original 320-wide screen-space field; the widescreen
        // simulation's wider view repeats it across its width (docs/WIDESCREEN_SIMULATION.md).
        const int repeat = d.kind == DotKind::Flake ? (std::max<int>(g.view_width, kViewWidth) + kViewWidth - 1) / kViewWidth : 1;
        for (int k = 0; k < repeat; ++k) {
            const int sx = d.x + k * kViewWidth;
            if (k > 0 && sx >= g.view_width) break;
            const int x = sx + dx, y = d.y + dy;
            if (x >= 0 && x < w && y >= 0 && y < h) im.at(x, y) = static_cast<u8>(im.at(x, y) | d.or_colour);
        }
    }
}

// Tiles and backdrop of the play field for raster camera (cx, cy) (enh_render's raster). The
// shake moves the world and the screen-fixed backdrop down by shake_rows: in the original image
// with its top rows black; under a free camera (`free`: cy already shows the world shake_rows
// higher) the world alone moves, in front of a backdrop that stays where it is (it is fixed to
// the screen, so a camera's jolt does not move it), and there is no black band.
void draw_tiles(const GameplayScene& g, const RenderAssets& a, int cx, int cy, int w, int ph, BackdropPolicy policy, bool free, Canvas& im) {
    const int shake = g.shake_rows;
    const int cyu = free ? cy + shake : cy;   // the raster camera without the shake
    const assets::LevelAssets& level = *a.level;
    const assets::LevelTiles& tiles = level.tiles;
    const int map_rows = g.map ? g.map->rows : level.info.map_rows;
    const int last_column = backing_end_column(level.info.id);
    const int cam_col = g.camera_x / 16;
    const int cam_row = (g.camera_y - g.fine_scroll) / 16;
    const int phase = g.anim_phase < 3 ? g.anim_phase : 0;
    for (int y = 0; y < ph; ++y) {
        for (int x = 0; x < w; ++x) {
            u8 c = backdrop(level, x, free ? y : y - shake, w, policy);
            const int wx = cx + x, wy = cyu + y - shake;
            const int col = divfloor(wx, 16), row = divfloor(wy, 16);
            const int pc = col - cam_col, pr = row - cam_row;
            const bool painted = pc >= 0 && pc < kPaintColumns && pr >= 0 && pr < kPaintRows &&
                                 g.paints[static_cast<std::size_t>(pr * kPaintColumns + pc)].valid;
            if (col >= 0 && col < last_column && row >= 0 && row < map_rows) {
                unsigned t = 0, cls = 0;
                if (g.map) {
                    t = g.map->at(col, row);
                    if (tiles.anim_flag[t]) t = tiles.anim_phase[static_cast<std::size_t>(phase)][t];
                    cls = tiles.tile_class[t];
                }
                if (painted) {
                    const TilePaint& p = g.paints[static_cast<std::size_t>(pr * kPaintColumns + pc)];
                    t = p.tile;
                    cls = p.tile_class;
                    if (cls) {
                        // The backdrop is screen-fixed: retarget the sampled patch when the
                        // presentation camera differs from the simulation camera.
                        const int bx = p.backdrop_x + wx - col * 16 + g.camera_x - cx;
                        const int by = p.backdrop_y + wy - row * 16 + g.camera_y - cyu + (free ? shake : 0);
                        c = backdrop(level, bx, by, w, policy);
                    }
                }
                const u8 pixel = tiles.graphic[t].pixels[static_cast<std::size_t>((wy - row * 16) * 16 + wx - col * 16)];
                if (cls == 0 || (cls >= 2 && pixel)) c = pixel;
            } else {
                c = 0;
            }
            if (!free && y < shake) c = 0;
            im.at(x, y) = c;
        }
    }
}

const SpritePosition* position_of(std::span<const SpritePosition> positions, u32 id) {
    for (const SpritePosition& p : positions)
        if (p.id == id) return &p;
    return nullptr;
}

// The place of a sprite: ONE rounding of its anchor's offset from the camera, plus the integer
// offset of its cel from the record position in the discrete view (`hot`: the frame's hot spot,
// FineScroll and, in the original image, ShakeRows; under a free camera the shake is the
// camera's, so it is taken out of the recorded row). A sprite that does not move therefore keeps
// its recorded place relative to the tiles (present_round(W - c) = W - raster_camera(c)), and
// sprites with equal displacement keep their distance to the pixel.
SpritePlacement place(const GameplayScene& g, const SceneSprite& s, const View& v, std::span<const SpritePosition> positions) {
    SpritePlacement p;
    if (s.screen_space) {
        p.x = p.anchor_x = s.screen_x;
        p.y = p.anchor_y = s.screen_y;
        return p;
    }
    const int hot_x = s.screen_x - (s.world_x - g.camera_x);
    const int hot_y = s.screen_y - (v.free ? g.shake_rows : 0) - (s.world_y - g.camera_y);
    double ax = s.world_x, ay = s.world_y;
    if (const SpritePosition* q = position_of(positions, s.id)) {
        ax = q->x;
        ay = q->y;
        p.moved = true;
    }
    p.anchor_x = present_round(ax - v.cam_x);
    p.anchor_y = present_round(ay - v.cam_y);
    p.x = p.anchor_x + hot_x;
    p.y = p.anchor_y + hot_y;
    return p;
}

// Sprites with their dots, foreground, trailing dots: enh_render's passes after the raster.
// A sprite with a presentation position moves by its anchor's displacement.
void draw_objects(const GameplayScene& g, const RenderAssets& a, const View& v, std::span<const SpritePosition> positions, Canvas& im) {
    const int w = v.w, ph = v.ph, cx = v.cx, cy = v.cy;
    const int dx = g.camera_x - cx, dy = g.camera_y - cy;
    std::size_t regular = g.sprites.size();
    while (regular && g.sprites[regular - 1].margin_only) --regular;
    // Appended margin sources are a rear pass; the original order and dot indices stay intact.
    std::vector<u8> saved;
    for (int rear = 0; rear < 2; ++rear) {
        const std::size_t begin = rear ? 0 : regular, end = rear ? regular : g.sprites.size();
        for (std::size_t i = begin; i < end; ++i) {
            if (rear) draw_dots(g, i, dx, dy, v, im);
            const SceneSprite& s = g.sprites[i];
            Cel cel{};
            if (!cel_for(a, s.frame, cel)) continue;
            const SpritePlacement p = place(g, s, v, positions);
            const int x = p.x, y = p.y;
            if (x >= w || x + cel.w < 0 || y >= ph || y + cel.h <= 0) continue;
            // Under a free camera the simulation's window has no place of its own in the
            // picture: a margin sprite is drawn whole.
            if (!s.margin_only || v.free) {
                draw_sprite(s, cel, x, y, w, ph, im);
                continue;
            }
            // Keep the simulation window's pixels (including a byte-shift carry at its edges):
            // only pixels beyond it belong to this rear pass.
            const int x0 = std::max(dx, 0), x1 = std::min(dx + int{g.view_width}, w);
            const int y0 = std::max(dy, 0), y1 = std::min(dy + int{g.view_height}, ph);
            const bool window = x0 < x1 && y0 < y1;
            if (window) {
                saved.resize(static_cast<std::size_t>((x1 - x0) * (y1 - y0)));
                for (int r = y0; r < y1; ++r)
                    std::memcpy(saved.data() + static_cast<std::size_t>((r - y0) * (x1 - x0)), &im.at(x0, r), static_cast<std::size_t>(x1 - x0));
            }
            draw_sprite(s, cel, x, y, w, ph, im);
            if (window) {
                for (int r = y0; r < y1; ++r)
                    std::memcpy(&im.at(x0, r), saved.data() + static_cast<std::size_t>((r - y0) * (x1 - x0)), static_cast<std::size_t>(x1 - x0));
            }
        }
    }
    // Foreground requests are world cells. Outside the original window, regenerate the
    // DrawForegroundOverSprites neighbourhood of each listed sprite (inside the window the
    // recorded requests are the truth). With moved sprites the whole neighbourhood is
    // regenerated everywhere and the recorded requests are not replayed: they would leave the
    // graphics at the old position. Under a free camera the recorded requests (the original
    // window's rows 0..159 only) are never replayed: every listed sprite's neighbourhood is
    // regenerated everywhere, from its presented place, in every picture.
    const bool moved = !positions.empty();
    const bool regenerate_all = moved || v.free;
    if (g.foreground_enabled && g.map && a.game) {
        const ExcludeRect window{true, g.camera_x, g.camera_y, g.camera_x + g.view_width, g.camera_y + g.view_height};
        const ExcludeRect none{false, 0, 0, 0, 0};
        const int last_column = backing_end_column(a.level->info.id);
        for (const SceneSprite& s : g.sprites) {
            if (s.screen_space) continue;
            // The world anchor of the presented place (the record position when not moved).
            const SpritePlacement p = place(g, s, v, positions);
            const int ix = p.anchor_x + cx, iy = p.anchor_y + cy;
            const ExcludeRect& keep = v.free || (moved && !s.margin_only) ? none : window;
            const int col = divfloor(ix, 16), row = divfloor(iy, 16);
            for (int r = row - 3; r <= row - ((iy % 16) == 0 ? 1 : 0); ++r) {
                for (int c = col - 2; c <= col + 1; ++c) {
                    if (r < 0 || r >= g.map->rows || c < 0 || c >= last_column) continue;
                    const u8 t = g.map->at(c, r);
                    if (a.level->file.tile_props.flags[t] & assets::kTileFlagForeground)
                        front_tile(front_graphic(a, t), c * 16 - cx, r * 16 - cy, w, ph, im, keep, cx, cy);
                }
            }
        }
    }
    if (a.game && !regenerate_all) {
        const ExcludeRect none{false, 0, 0, 0, 0};
        // The original image itself (320 columns at the simulation camera): its linear layout.
        const bool original = w == kScreenWidth && cx == g.camera_x && cy == g.camera_y;
        for (const ForegroundTile& f : g.foreground) {
            if (original) front_tile_linear(front_graphic(a, f.tile), f.column * 16 - cx, f.row * 16 - cy, ph, im);
            else front_tile(front_graphic(a, f.tile), f.column * 16 - cx, f.row * 16 - cy, w, ph, im, none, cx, cy);
        }
    }
    draw_dots(g, regular, dx, dy, v, im);
}

// ---- destructive transitions --------------------------------------------------------------------

// Where the original image's cleared runs go in the output. The original image sits at (dx, dy)
// in the play field; a run that reaches an edge of the original 320 columns extends to the edge
// of the output (presenter.c "an interval reaching an original edge extends to the view edge").
// HUD rows are only written when the strip is in its original place (320 columns); otherwise
// the HUD is cut by the iris circle instead.
struct SpanTarget {
    Canvas& im;
    int dx, dy;
    bool world_hud_rows;   // HudLayout::None: rows 176..199 are play field
    void clear(int row, int x0, int x1) const {
        const bool world = row < kHudTop || world_hud_rows;
        if (!world && im.width != kScreenWidth) return;
        const int y = world ? row + dy : row;
        const int left = x0 == 0 ? 0 : x0 + (world ? dx : 0);
        const int right = x1 == kScreenWidth ? im.width : x1 + (world ? dx : 0);
        im.fill_rows(y, y + 1, left, right);
    }
};

// Clears positions [at, end) of the original 320x200 linear image (spans crossing x = 320 enter
// the next row).
void clear_linear(const SpanTarget& out, unsigned at, unsigned end) {
    end = std::min(end, 320u * 200u);
    while (at < end) {
        const unsigned row = at / 320, x0 = at % 320, x1 = std::min(320u, x0 + (end - at));
        out.clear(static_cast<int>(row), static_cast<int>(x0), static_cast<int>(x1));
        at += x1 - x0;
    }
}

// BlackoutSpan (MODULE2 cs:32DE; c/render.c): the head/run/tail byte arithmetic, including the
// unaligned head's over-clear and the run decrement on the aligned head path.
void blackout_span(const SpanTarget& out, u16 x, u16 width, u16 y) {
    if (x >= 0x140 || width > 0x140 || y >= 0xC8) return;
    unsigned at = y * 320u + (x / 8u) * 8u;
    unsigned w = width;
    if ((x & 7) || w >= 8) {
        clear_linear(out, at + (x & 7u), at + 8);
        at += 8;
        w += x & 7u;
    }
    if (w >> 3) {
        const unsigned n = ((w >> 3) - 1) * 8;
        clear_linear(out, at, at + n);
        at += n;
    }
    if (w & 7) clear_linear(out, at, at + (w & 7));
}

// One frame of RunIrisClose's blackout (MODULE2 cs:31F4; c/render.c): the 65-point quarter
// circle walk, then the scan from the bottom row with its four mirrored spans per row.
void iris_pass(const SpanTarget& out, const Transition& t, const IrisPass& p) {
    const u8 r = static_cast<u8>(p.radius);
    const u16 cx = static_cast<u16>(t.centre_x), cy = static_cast<u16>(t.centre_y), bottom = t.iris_bottom_row;
    u16 xs[65] = {}, ys[65] = {};
    int count = 0;
    u16 prev = 0x7D0;
    for (int a = 0; a <= 64; ++a) {
        // mul byte ptr IrisRadius (unsigned 8x8), sar ax, 6, add the centre (16-bit words).
        const u16 yy = static_cast<u16>((static_cast<i16>(kIrisCosine[a] * r) >> 6) + cy);
        if (static_cast<i16>(yy) < static_cast<i16>(prev) && static_cast<i16>(yy) < static_cast<i16>(bottom)) {
            prev = yy;
            ys[count] = yy;
            xs[count] = static_cast<u16>((static_cast<i16>(kIrisSine[a] * r) >> 6) + cx);
            ++count;
        }
    }
    int remaining = count, n = 0;
    u16 span_x = cx, row = bottom;
    for (;;) {
        const u16 point = n < count ? ys[n] : p.stale_row;
        if (point == row) {
            if (--remaining < 0) break;
            span_x = xs[n++];
        }
        const u16 w = static_cast<u16>(0x140 - span_x);
        blackout_span(out, span_x, w, row);
        const u16 mirror = static_cast<u16>((cy << 1) - row);
        blackout_span(out, span_x, w, mirror);
        const u16 w2 = static_cast<u16>((cx << 1) - span_x);
        blackout_span(out, 0, w2, mirror);
        blackout_span(out, 0, w2, row);
        row = static_cast<u16>(row - 1);
        if (row == 0) break;
    }
}

// Colour 0 outside the circle of `radius` around (ix, iy), rows y0..y1 (enh_render_iris).
void cut_circle(Canvas& im, double ix, double iy, double radius, int y0, int y1) {
    for (int y = std::max(y0, 0); y < std::min(y1, im.height); ++y)
        for (int x = 0; x < im.width; ++x)
            if ((x - ix) * (x - ix) + (y - iy) * (y - iy) > radius * radius) im.at(x, y) = 0;
}

void draw_iris_sprites(const Transition& t, const RenderAssets& a, int dx, int dy, int ph, Canvas& im) {
    for (const SceneSprite& s : t.iris_sprites) {
        Cel cel{};
        if (cel_for(a, s.frame, cel))
            draw_sprite(s, cel, s.screen_x + (s.screen_space ? 0 : dx), s.screen_y + (s.screen_space ? 0 : dy), im.width, ph, im);
    }
}

// The original's row (0..175) that play-field row y of a field `ph` rows high stands for: the
// wipes are screen effects, spread over the play field's own rows.
int original_row(int y, int ph) { return static_cast<int>(static_cast<i64>(y) * kPlayRows / ph); }

// (dx, dy): the original image's place in the output, its own shake included.
void apply_transition(const Scene& scene, const RenderAssets& a, const GameplayRenderOptions& o, int dx, int dy, int ph, bool free, Canvas& im) {
    const Transition& t = scene.transition;
    const int w = im.width;
    if (o.transition == TransitionDraw::Off) return;
    if (o.transition == TransitionDraw::Circle) {
        if (t.kind != TransitionKind::Iris) return;
        cut_circle(im, dx + t.centre_x, dy + t.centre_y, o.transition_value, 0, im.height);
        draw_iris_sprites(t, a, dx, dy, ph, im);
        return;
    }
    if (o.transition == TransitionDraw::Curtain) {
        for (int x = 0; x < w; ++x)
            if (std::fabs(x + 0.5 - w / 2.0) >= o.transition_value) im.fill_rows(0, ph, x, x + 1);
        return;
    }
    if (o.transition == TransitionDraw::Bands) {
        for (int y = 0; y < ph; ++y) {
            const int row = original_row(y, ph);
            if (row < o.transition_value || row >= kPlayRows - o.transition_value) im.fill_rows(y, y + 1, 0, w);
        }
        return;
    }
    switch (t.kind) {
    case TransitionKind::Iris: {
        const double ix = dx + t.centre_x, iy = dy + t.centre_y;
        if (free) {
            // The picture's rows and columns are not the original image's: the span arithmetic
            // would be exact nowhere. The published circle, over the whole picture.
            cut_circle(im, ix, iy, t.radius, 0, im.height);
            draw_iris_sprites(t, a, dx, dy, ph, im);
            break;
        }
        const SpanTarget target{im, dx, dy, o.hud == HudLayout::None};
        for (const IrisPass& p : t.iris_passes) iris_pass(target, t, p);
        if (w != kScreenWidth || dx != 0 || dy != 0) {
            // Beyond the original image the spans say nothing until they reach an edge: the
            // columns beside it and the play-field rows above and below it follow the published
            // circle (as the smoothed steps do), and so does a moved HUD, which cannot take the
            // original's spans.
            const int top = dy, bottom = dy + (o.hud == HudLayout::None ? kScreenHeight : kPlayRows);
            const double r2 = static_cast<double>(t.radius) * t.radius;
            for (int y = 0; y < ph; ++y)
                for (int x = 0; x < w; ++x)
                    if ((x < dx || x >= dx + kScreenWidth || y < top || y >= bottom) && (x - ix) * (x - ix) + (y - iy) * (y - iy) > r2) im.at(x, y) = 0;
            if (o.hud != HudLayout::None && w != kScreenWidth) cut_circle(im, ix, iy, t.radius, kHudTop, kScreenHeight);
        }
        draw_iris_sprites(t, a, dx, dy, ph, im);
        break;
    }
    case TransitionKind::StaggeredBlocks: {
        // ClearStaggeredBlocks (MODULE2 cs:30C6): band k = rows 10k..10k+9 and 166-10k..175-10k,
        // whole rows of the output: of the original image where it lies, of the play field's own
        // rows under a free camera.
        const int steps = std::min<int>(t.step, 9);
        if (free) {
            for (int y = 0; y < ph; ++y) {
                const int row = original_row(y, ph);
                for (int k = 0; k < steps; ++k)
                    if ((row >= 10 * k && row < 10 * k + 10) || (row >= 166 - 10 * k && row < 176 - 10 * k)) im.fill_rows(y, y + 1, 0, w);
            }
            break;
        }
        for (int k = 0; k < steps; ++k) {
            im.fill_rows(std::max(10 * k + dy, 0), std::min(10 * k + 10 + dy, kPlayRows), 0, w);
            im.fill_rows(std::max(166 - 10 * k + dy, 0), std::min(176 - 10 * k + dy, kPlayRows), 0, w);
        }
        break;
    }
    case TransitionKind::ColumnReveal: {
        // RevealLevelColumns (MODULE2 cs:309B): step k copied columns 10-k and 10+k; column 0
        // is never copied. Wider outputs map x to the original column floor(x * 20 / width);
        // the whole play field's rows.
        const int steps = std::min<int>(t.step, 10);
        for (int x = 0; x < w; ++x) {
            const int col = static_cast<int>(static_cast<i64>(x) * 20 / w);
            const int distance = col > 10 ? col - 10 : 10 - col;
            if (distance < steps && col >= 1) continue;
            for (int y = 0; y < ph; ++y) im.at(x, y) = 0;
        }
        break;
    }
    default: break;
    }
}

}  // namespace

RasterOrigin gameplay_raster(const GameplayScene& g, const GameplayRenderOptions& o) {
    if (!o.camera_set) return {g.camera_x - (std::max(o.width, kScreenWidth) - kScreenWidth) / 2, g.camera_y};
    return {raster_camera(o.camera_x), raster_camera(o.free_camera ? o.camera_y - g.shake_rows : o.camera_y)};
}

void gameplay_placements(const Scene& scene, const RenderAssets& assets, const GameplayRenderOptions& options, std::vector<SpritePlacement>& out) {
    out.clear();
    if (scene.kind != SceneKind::Gameplay) return;
    const GameplayScene& g = scene.game;
    const int w = std::max(options.width, kScreenWidth);
    const View v = make_view(g, options, w, options.hud == HudLayout::None ? kScreenHeight : kPlayRows);
    for (std::size_t i = 0; i < g.sprites.size(); ++i) {
        SpritePlacement p = place(g, g.sprites[i], v, options.positions);
        p.index = i;
        Cel cel{};
        if (cel_for(assets, g.sprites[i].frame, cel)) {
            p.w = cel.w;
            p.h = cel.h;
        }
        out.push_back(p);
    }
}

void render_gameplay(const Scene& scene, const RenderAssets& assets, const GameplayRenderOptions& options, IndexedFrame& out) {
    const int w = std::max(options.width, kScreenWidth);
    out.resize(w, kScreenHeight);
    out.palette = scene.palette;
    out.blank = scene.blank;
    if (scene.kind != SceneKind::Gameplay || !assets.game || !assets.level || !assets.sprites) return;
    const GameplayScene& g = scene.game;
    Canvas im{out.pixels.data(), w, kScreenHeight};
    const int ph = options.hud == HudLayout::None ? kScreenHeight : kPlayRows;
    // The presentation camera, its raster, and the original image's place in the output (with
    // the image's own shake: under a free camera the raster carries it).
    const View v = make_view(g, options, w, ph);
    const int dx = g.camera_x - v.cx;
    const int dy = g.camera_y - (v.free ? v.cy + g.shake_rows : v.cy);
    if (g.world_valid()) {
        draw_tiles(g, assets, v.cx, v.cy, w, ph, options.backdrop, v.free, im);
    } else {
        draw_panel(g, assets, dx, dy, im);
    }
    draw_objects(g, assets, v, options.positions, im);
    if (options.hud != HudLayout::None) draw_hud(g.hud, assets, kHudTop, options.hud, im);
    apply_transition(scene, assets, options, dx, dy, ph, v.free, im);
}

void render_faithful(const Scene& scene, const RenderAssets& assets, IndexedFrame& out) {
    if (scene.kind == SceneKind::Screen) {
        render_screen(scene, assets, out);
        return;
    }
    render_gameplay(scene, assets, GameplayRenderOptions{}, out);
}

}  // namespace pre2::render
