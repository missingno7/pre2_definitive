// Port of pre2_recon native/enh_render.c (commit 314aa21537ec5cef08722405405d7ef663025fdd): the
// semantic gameplay renderer that equals the faithful picture at 320x200 (22,842 gameplay
// frames, 0 differing pixels in the reconstruction's tests). Same algorithm, constants and
// quirks: the sprite pass is the original's byte-mask blitter (blink clear, flash, shifted carry
// fringe, clipped-flash clear + four white passes, mirrored traversal, 16-bit source wrap),
// foreground tiles ignore ShakeRows, dots OR colours. Differences: input is the native Scene;
// the destructive transition pages (iris, staggered blocks, column reveal) are regenerated from
// the Scene's transition data instead of the capture's retained interval sets (the iris span
// walk is native/enh_capture.c + c/render.c RunIrisClose/BlackoutSpan); integer cameras only;
// position overrides (interpolation) are not part of the faithful path.
#include "render/faithful.hpp"

#include <algorithm>
#include <cstring>
#include <vector>

#include "render/screens.hpp"

namespace pre2::render {

namespace {

constexpr int kPlayRows = kViewHeight;   // 176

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

// Playable backing columns (native/level_regions.c backing policy): level 9 keeps its panel
// graphics in columns 20..49, which are never world scenery.
int end_column(int level) { return level == 9 ? 20 : 256; }

const assets::Tile16* front_graphic(const RenderAssets& a, u8 tile) {
    // DrawForegroundTile: the graphic offset is TileForegroundGraphic << 7 in a 16-bit register.
    const unsigned g = static_cast<unsigned>(a.level->file.tile_props.foreground_graphic[tile]) & 0x1FFu;
    const auto& tiles = a.game->front_tiles.tiles;
    return g < tiles.size() ? &tiles[g] : nullptr;
}

// One foreground graphic with its top-left at (ox, oy), colour 0 transparent. `exclude` (world
// rectangle of the simulation window) skips pixels the original window already covers.
struct WorldRect {
    bool active;
    int x0, y0, x1, y1;
};
void front_tile(const assets::Tile16* g, int ox, int oy, int w, int h, Canvas& im, const WorldRect& exclude, int cx, int cy) {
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

// The HUD strip at rows top..top+23, the original 320 columns placed at ox.
void draw_hud(const HudStrip& hud, const RenderAssets& a, int top, int ox, Canvas& im) {
    im.fill_rows(top, top + kHudHeight, 0, im.width);
    for (const HudElement& e : hud.elements) {
        for (int y = e.y0; y < e.y1; ++y) {
            if (y < 0 || y >= kHudHeight || top + y >= im.height) continue;
            for (int x = e.x0; x < e.x1; ++x) {
                if (x + ox < 0 || x + ox >= im.width) continue;
                im.at(x + ox, top + y) = hud_pixel(a, e.art, e.index, x - e.x, y - e.y);
            }
        }
    }
}

void draw_panel(const GameplayScene& g, const RenderAssets& a, int ox, Canvas& im) {
    for (const PanelGlyph& p : g.panel) {
        const int w = HudStrip::art_width(p.art), h = HudStrip::art_height(p.art);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const int px = p.x + x + ox, py = p.y + y;
                if (px < 0 || px >= im.width || py < 0 || py >= im.height) continue;
                im.at(px, py) = hud_pixel(a, p.art, p.index, x, y);
            }
        }
    }
}

// ---- the play field ---------------------------------------------------------------------------

void draw_dots(const GameplayScene& g, std::size_t before, int dx, int dy, int w, int h, Canvas& im) {
    for (const SceneDot& d : g.dots) {
        if (d.before_sprite != before) continue;
        const int x = d.x + dx, y = d.y + dy;
        if (x >= 0 && x < w && y >= 0 && y < h) im.at(x, y) = static_cast<u8>(im.at(x, y) | d.or_colour);
    }
}

// Tiles and backdrop of the play field for presentation camera (cx, cy) (enh_render's raster).
void draw_tiles(const GameplayScene& g, const RenderAssets& a, int cx, int cy, int w, int ph, BackdropPolicy policy, Canvas& im) {
    const assets::LevelAssets& level = *a.level;
    const assets::LevelTiles& tiles = level.tiles;
    const int map_rows = g.map ? g.map->rows : level.info.map_rows;
    const int last_column = end_column(level.info.id);
    const int cam_col = g.camera_x / 16;
    const int cam_row = (g.camera_y - g.fine_scroll) / 16;
    const int phase = g.anim_phase < 3 ? g.anim_phase : 0;
    for (int y = 0; y < ph; ++y) {
        for (int x = 0; x < w; ++x) {
            u8 c = backdrop(level, x, y - g.shake_rows, w, policy);
            const int wx = cx + x, wy = cy + y - g.shake_rows;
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
                        const int by = p.backdrop_y + wy - row * 16 + g.camera_y - cy;
                        c = backdrop(level, bx, by, w, policy);
                    }
                }
                const u8 pixel = tiles.graphic[t].pixels[static_cast<std::size_t>((wy - row * 16) * 16 + wx - col * 16)];
                if (cls == 0 || (cls >= 2 && pixel)) c = pixel;
            } else {
                c = 0;
            }
            if (y < g.shake_rows) c = 0;
            im.at(x, y) = c;
        }
    }
}

// Sprites with their dots, foreground, trailing dots: enh_render's passes after the raster.
void draw_objects(const GameplayScene& g, const RenderAssets& a, int cx, int cy, int w, int ph, Canvas& im) {
    const int dx = g.camera_x - cx, dy = g.camera_y - cy;
    std::size_t regular = g.sprites.size();
    while (regular && g.sprites[regular - 1].margin_only) --regular;
    // Appended margin sources are a rear pass; the original order and dot indices stay intact.
    std::vector<u8> saved;
    for (int rear = 0; rear < 2; ++rear) {
        const std::size_t begin = rear ? 0 : regular, end = rear ? regular : g.sprites.size();
        for (std::size_t i = begin; i < end; ++i) {
            if (rear) draw_dots(g, i, dx, dy, w, ph, im);
            const SceneSprite& s = g.sprites[i];
            Cel cel{};
            if (!cel_for(a, s.frame, cel)) continue;
            const int x = s.screen_x + (s.screen_space ? 0 : dx);
            const int y = s.screen_y + (s.screen_space ? 0 : dy);
            if (x >= w || x + cel.w < 0 || y >= ph || y + cel.h <= 0) continue;
            if (!s.margin_only) {
                draw_sprite(s, cel, x, y, w, ph, im);
                continue;
            }
            // Keep the simulation window's pixels (including a byte-shift carry at its edges):
            // only pixels beyond it belong to this rear pass.
            const int x0 = std::max(dx, 0), x1 = std::min(dx + kViewWidth, w);
            const int y0 = std::max(dy, 0), y1 = std::min(dy + kViewHeight, ph);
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
    // DrawForegroundOverSprites neighbourhood of each listed sprite (wider outputs only: inside
    // the window the recorded requests are the truth).
    if (g.foreground_enabled && g.map && a.game) {
        const WorldRect window{true, g.camera_x, g.camera_y, g.camera_x + kViewWidth, g.camera_y + kViewHeight};
        const int last_column = end_column(a.level->info.id);
        for (const SceneSprite& s : g.sprites) {
            if (s.screen_space) continue;
            const int ix = s.world_x, iy = s.world_y;
            const int col = divfloor(ix, 16), row = divfloor(iy, 16);
            for (int r = row - 3; r <= row - ((iy % 16) == 0 ? 1 : 0); ++r) {
                for (int c = col - 2; c <= col + 1; ++c) {
                    if (r < 0 || r >= g.map->rows || c < 0 || c >= last_column) continue;
                    const u8 t = g.map->at(c, r);
                    if (a.level->file.tile_props.flags[t] & assets::kTileFlagForeground)
                        front_tile(front_graphic(a, t), c * 16 - cx, r * 16 - cy, w, ph, im, window, cx, cy);
                }
            }
        }
    }
    if (a.game) {
        const WorldRect none{false, 0, 0, 0, 0};
        for (const ForegroundTile& f : g.foreground)
            front_tile(front_graphic(a, f.tile), f.column * 16 - cx, f.row * 16 - cy, w, ph, im, none, cx, cy);
    }
    draw_dots(g, regular, dx, dy, w, ph, im);
}

// ---- destructive transitions --------------------------------------------------------------------

// Clears positions [at, end) of the original 320x200 linear image (spans crossing x = 320 enter
// the next row), placed at column offset ox of the canvas.
void clear_linear(Canvas& im, int ox, unsigned at, unsigned end) {
    for (unsigned p = at; p < end && p < 320u * 200u; ++p) {
        const int x = static_cast<int>(p % 320) + ox, y = static_cast<int>(p / 320);
        if (x >= 0 && x < im.width && y < im.height) im.at(x, y) = 0;
    }
}

// BlackoutSpan (MODULE2 cs:32DE; c/render.c): the head/run/tail byte arithmetic, including the
// unaligned head's over-clear and the run decrement on the aligned head path.
void blackout_span(Canvas& im, int ox, u16 x, u16 width, u16 y) {
    if (x >= 0x140 || width > 0x140 || y >= 0xC8) return;
    unsigned at = y * 320u + (x / 8u) * 8u;
    unsigned w = width;
    if ((x & 7) || w >= 8) {
        clear_linear(im, ox, at + (x & 7u), at + 8);
        at += 8;
        w += x & 7u;
    }
    if (w >> 3) {
        const unsigned n = ((w >> 3) - 1) * 8;
        clear_linear(im, ox, at, at + n);
        at += n;
    }
    if (w & 7) clear_linear(im, ox, at, at + (w & 7));
}

// One frame of RunIrisClose's blackout (MODULE2 cs:31F4; c/render.c): the 65-point quarter
// circle walk, then the scan from the bottom row with its four mirrored spans per row.
void iris_pass(Canvas& im, int ox, const Transition& t, const IrisPass& p) {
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
        blackout_span(im, ox, span_x, w, row);
        const u16 mirror = static_cast<u16>((cy << 1) - row);
        blackout_span(im, ox, span_x, w, mirror);
        const u16 w2 = static_cast<u16>((cx << 1) - span_x);
        blackout_span(im, ox, 0, w2, mirror);
        blackout_span(im, ox, 0, w2, row);
        row = static_cast<u16>(row - 1);
        if (row == 0) break;
    }
}

void apply_transition(const Scene& scene, const RenderAssets& a, int ox, Canvas& im) {
    const Transition& t = scene.transition;
    switch (t.kind) {
    case TransitionKind::Iris: {
        for (const IrisPass& p : t.iris_passes) iris_pass(im, ox, t, p);
        for (const SceneSprite& s : t.iris_sprites) {
            Cel cel{};
            if (cel_for(a, s.frame, cel)) draw_sprite(s, cel, s.screen_x + (s.screen_space ? 0 : ox), s.screen_y, im.width, kPlayRows, im);
        }
        break;
    }
    case TransitionKind::StaggeredBlocks: {
        // ClearStaggeredBlocks (MODULE2 cs:30C6): band k = rows 10k..10k+9 and 166-10k..175-10k.
        const int steps = std::min<int>(t.step, 9);
        for (int k = 0; k < steps; ++k) {
            im.fill_rows(10 * k, 10 * k + 10, 0, im.width);
            im.fill_rows(166 - 10 * k, 176 - 10 * k, 0, im.width);
        }
        break;
    }
    case TransitionKind::ColumnReveal: {
        // RevealLevelColumns (MODULE2 cs:309B): step k copied columns 10-k and 10+k; column 0
        // is never copied. Wider outputs map x to the original column floor(x * 20 / width).
        const int steps = std::min<int>(t.step, 10);
        for (int x = 0; x < im.width; ++x) {
            const int col = static_cast<int>(static_cast<i64>(x) * 20 / im.width);
            const int distance = col > 10 ? col - 10 : 10 - col;
            if (distance < steps && col >= 1) continue;
            for (int y = 0; y < kPlayRows; ++y) im.at(x, y) = 0;
        }
        break;
    }
    default: break;
    }
}

}  // namespace

void render_gameplay(const Scene& scene, const RenderAssets& assets, const GameplayRenderOptions& options, IndexedFrame& out) {
    const int w = std::max(options.width, kScreenWidth);
    out.resize(w, kScreenHeight);
    out.palette = scene.palette;
    out.blank = scene.blank;
    if (scene.kind != SceneKind::Gameplay || !assets.game || !assets.level || !assets.sprites) return;
    const GameplayScene& g = scene.game;
    Canvas im{out.pixels.data(), w, kScreenHeight};
    const int ox = (w - kScreenWidth) / 2;
    const int cx = g.camera_x - ox, cy = g.camera_y;   // presentation camera (top-left world pixel)
    if (g.world_valid()) {
        draw_tiles(g, assets, cx, cy, w, kPlayRows, options.backdrop, im);
    } else {
        draw_panel(g, assets, ox, im);
    }
    draw_objects(g, assets, cx, cy, w, kPlayRows, im);
    draw_hud(g.hud, assets, kHudTop, ox, im);
    apply_transition(scene, assets, ox, im);
}

void render_faithful(const Scene& scene, const RenderAssets& assets, IndexedFrame& out) {
    if (scene.kind == SceneKind::Screen) {
        render_screen(scene, assets, out);
        return;
    }
    render_gameplay(scene, assets, GameplayRenderOptions{}, out);
}

}  // namespace pre2::render
