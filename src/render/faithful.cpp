// Port of pre2_recon native/enh_render.c (commit 314aa21537ec5cef08722405405d7ef663025fdd): the
// semantic gameplay renderer that equals the faithful picture at 320x200 (22,842 gameplay
// frames, 0 differing pixels in the reconstruction's tests). Same algorithm, constants and
// quirks: the sprite pass is the original's byte-mask blitter (render/blit.hpp: blink clear,
// flash, shifted carry fringe, clipped-flash clear + four white passes, mirrored traversal,
// 16-bit source wrap), foreground tiles ignore ShakeRows, dots OR colours. Differences: input is
// the native Scene; the destructive transition pages (iris, staggered blocks, column reveal) are
// regenerated from the Scene's transition data instead of the capture's retained interval sets
// (the iris span walk is native/enh_capture.c + c/render.c RunIrisClose/BlackoutSpan); a
// presentation camera with a fraction, placed by one rounding (faithful.hpp present_round,
// raster_camera).
#include "render/faithful.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "render/blit.hpp"
#include "render/regions.hpp"
#include "render/scene_compare.hpp"
#include "render/screens.hpp"

namespace pre2::render {

namespace {

constexpr int kPlayRows = kViewHeight;   // 176

// SineTable / CosineTable: the 65 entries of a quarter circle (radius 64) RunIrisClose reads.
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
constexpr bool kSeamlessBackdrop[assets::kLevelCount] = {true, true, true, false, false, false, false, true,
                                        true, true, false, false, false, false, true, false};

// ---- backdrop, tiles, foreground --------------------------------------------------------------

int backdrop_address(const assets::LevelAssets& level, int x, int y, int w, int left, BackdropPolicy mode) {
    constexpr int kWidth = kScreenWidth, kHeight = kScreenHeight;   // the BACKn picture
    const assets::IndexedImage& b = level.backdrop;
    if (y < 0 || y >= kHeight || b.width != kWidth || b.height < kHeight) return -1;
    int sx = x - left;
    const int id = level.info.id;
    if (id >= 0 && id < assets::kLevelCount && kSeamlessBackdrop[id]) {
        sx %= kWidth;
        if (sx < 0) sx += kWidth;
    } else if (mode == BackdropPolicy::Stretch) {
        sx = static_cast<int>(static_cast<i64>(x) * kWidth / w);
    } else if (mode == BackdropPolicy::Mirror) {
        sx %= 2 * kWidth;
        if (sx < 0) sx += 2 * kWidth;
        if (sx >= kWidth) sx = 2 * kWidth - 1 - sx;
    }
    if (sx < 0 || sx >= kWidth) return -1;
    return y * kWidth + sx;
}

u8 backdrop(const assets::LevelAssets& level, int x, int y, int w, int left, BackdropPolicy mode) {
    const auto address = backdrop_address(level, x, y, w, left, mode);
    return address < 0 ? 0 : level.backdrop.pixels[address];
}

// BACKn is already decoded at 320 columns. For wider windows expand it once
// in palette indices so fades and palette cycling don't invalidate it.
const u8* prepared_backdrop(const assets::LevelAssets& level, int w, int left, BackdropPolicy policy, GameplayLayers* layers) {
    const auto& b = level.backdrop;
    if (w == kScreenWidth && b.width == w && b.height >= kScreenHeight) return b.pixels.data();
    if (!layers) return nullptr;
    auto& image = layers->backdrop;
    if (layers->level != &level || layers->policy != policy || image.width != w || layers->backdrop_left != left) {
        image.pixels.resize(static_cast<std::size_t>(w) * kScreenHeight);
        for (int y = 0; y < kScreenHeight; ++y)
            for (int x = 0; x < w; ++x)
                image.pixels[static_cast<std::size_t>(y * w + x)] = backdrop(level, x, y, w, left, policy);
        image.width = w;
        image.height = kScreenHeight;
        layers->level = &level;
        layers->policy = policy;
        layers->backdrop_left = left;
    }
    return image.pixels.data();
}

const assets::Tile16* front_graphic(const RenderAssets& a, u8 tile) {
    // DrawForegroundTile addresses the graphic at TileForegroundGraphic << 7 in 16 bits: only the
    // low nine bits of the number count.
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
void front_tile(const assets::Tile16* g, int ox, int oy, int w, int h, Canvas& im, const ExcludeRect& exclude, int raster_x, int raster_y) {
    if (!g) return;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            const int px = ox + x, py = oy + y;
            if (px < 0 || px >= w || py < 0 || py >= h) continue;
            if (exclude.active && px + raster_x >= exclude.x0 && px + raster_x < exclude.x1 && py + raster_y >= exclude.y0 && py + raster_y < exclude.y1) continue;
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
    const int w = HudStrip::art_width(e.art), h = HudStrip::art_height(e.art);
    const auto* art = im.replacement(hud_key(e.art, e.index), w, h);
    for (int y = e.y0; y < e.y1; ++y) {
        if (y < 0 || y >= kHudHeight || top + y >= im.height) continue;
        for (int x = x0; x < x1; ++x) {
            if (x + ox < 0 || x + ox >= im.width) continue;
            im.at(x + ox, top + y) = hud_pixel(a, e.art, e.index, x - e.x, y - e.y);
            if (art)
                im.pack->put((top + y) * im.width + x + ox, *art, x - e.x, y - e.y, w, h);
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
        const auto* art = im.replacement(hud_key(p.art, p.index), w, h);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const int px = p.x + x + ox, py = p.y + y + oy;
                if (px < 0 || px >= im.width || py < 0 || py >= im.height) continue;
                im.at(px, py) = hud_pixel(a, p.art, p.index, x, y);
                if (art) im.pack->put(py * im.width + px, *art, x, y, w, h);
            }
        }
    }
}

// ---- the play field ---------------------------------------------------------------------------

// The world-to-screen transform of one picture.
struct View {
    double cam_x = 0, cam_y = 0;   // the camera anchors are placed against
    int raster_x = 0, raster_y = 0;  // the tile raster's camera (gameplay_raster): world pixel at the play field's top-left
    int w = 0, ph = 0;             // output width, play field rows
    bool interpolating = false;    // GameplayRenderOptions::interpolating
};

View make_view(const GameplayScene& g, const GameplayRenderOptions& o, int w, int ph) {
    View v;
    const RasterOrigin r = gameplay_raster(g, o);
    v.raster_x = r.x;
    v.raster_y = r.y;
    v.cam_x = o.camera_set ? o.camera_x : r.x;
    v.cam_y = o.camera_set ? o.camera_y : r.y;
    v.w = w;
    v.ph = ph;
    v.interpolating = o.interpolating;
    return v;
}

// The points plotted before sprite `before` (== the regular sprite count: after the foreground).
// Particles and flies are world points: their window coordinates move by the original
// image's place (image_x, image_y).
void draw_dots(const GameplayScene& g, std::size_t before, int image_x, int image_y, const View& v, Canvas& im) {
    const int w = v.w, h = v.ph;
    for (const SceneDot& d : g.dots) {
        if (d.before_sprite != before) continue;
        // A margin point never lands in the simulation's window.
        if (d.margin_only && d.x >= 0 && d.x < g.view_width && d.y >= 0 && d.y < g.view_height) continue;
        // The flake field is the original 320-wide screen-space field; the widescreen
        // simulation's wider view repeats it across its width (docs/WIDESCREEN_SIMULATION.md).
        const int repeat = d.kind == DotKind::Flake ? (std::max<int>(g.view_width, kViewWidth) + kViewWidth - 1) / kViewWidth : 1;
        for (int k = 0; k < repeat; ++k) {
            const int sx = d.x + k * kViewWidth;
            if (k > 0 && sx >= g.view_width) break;
            const int x = sx + image_x, y = d.y + image_y;
            if (x >= 0 && x < w && y >= 0 && y < h) im.at(x, y) = static_cast<u8>(im.at(x, y) | d.or_colour);
        }
    }
}

// Tiles and backdrop of the play field for the raster camera (raster_x, raster_y) (enh_render's
// raster). The shake moves the world and the screen-fixed backdrop down by shake_rows, with the
// top rows black.
void draw_tiles(const GameplayScene& g, const RenderAssets& a, int raster_x, int raster_y, int w, int ph, int backdrop_left, BackdropPolicy policy,
                Canvas& im, GameplayLayers* layers) {
    const int shake = g.shake_rows;
    const assets::LevelAssets& level = *a.level;
    const assets::LevelTiles& tiles = level.tiles;
    const int map_rows = g.map ? g.map->rows : level.info.map_rows;
    const int last_column = backing_end_column(level.info.id);
    const int cam_col = g.camera_x / 16;
    const int cam_row = (g.camera_y - g.fine_scroll) / 16;
    const int phase = g.anim_phase < 3 ? g.anim_phase : 0;
    // The frame starts cleared. Clip the visible cells to the map and leave
    // the shake band and any off-map margins black.
    const int top = std::max(0, shake);
    const u8* background = prepared_backdrop(level, w, backdrop_left, policy, layers);
    if (background) {
        const int left = std::max(0, -raster_x), right = std::min(w, last_column * 16 - raster_x);
        const int first = std::max(top, shake - raster_y);
        const int end = std::min({ph, kScreenHeight + shake, map_rows * 16 + shake - raster_y});
        if (first < end && left < right) {
            if (layers && layers->mapped_level >= 0)
                for (int y = first; y < end; ++y)
                    for (int x = left; x < right; ++x)
                        layers->addresses[y * w + x] = -2 - backdrop_address(level, x, y - shake, w, backdrop_left, policy);
            if (right - left == w) {
                std::memcpy(&im.at(0, first), background + (first - shake) * w, static_cast<std::size_t>(end - first) * w);
            } else {
                for (int y = first; y < end; ++y)
                    std::memcpy(&im.at(left, y), background + (y - shake) * w + left, static_cast<std::size_t>(right - left));
            }
        }
    }
    const int first_row = std::max(0, floor_div(raster_y + top - shake, 16));
    const int first_col = std::max(0, floor_div(raster_x, 16));
    for (int row = first_row; row < map_rows; ++row) {
        const int oy = row * 16 - raster_y + shake;
        if (oy >= ph) break;
        const int y0 = std::max(top, oy), y1 = std::min(ph, oy + 16);
        for (int col = first_col; col < last_column; ++col) {
            const int ox = col * 16 - raster_x;
            if (ox >= w) break;
            const int x0 = std::max(0, ox), x1 = std::min(w, ox + 16);
            const int count = x1 - x0;
            const int pc = col - cam_col, pr = row - cam_row;
            const TilePaint* paint = pc >= 0 && pc < kPaintColumns && pr >= 0 && pr < kPaintRows
                ? &g.paints[static_cast<std::size_t>(pr * kPaintColumns + pc)] : nullptr;
            unsigned t = 0, cls = 0;
            int bx = x0, by = oy - shake;
            if (paint && paint->valid) {
                t = paint->tile;
                cls = paint->tile_class;
                // The saved patch was sampled for the ring's tile camera.
                // Keep it screen-fixed when the presentation camera moves.
                bx = paint->backdrop_x + x0 - ox + cam_col * 16 - raster_x;
                by = paint->backdrop_y + g.camera_y - raster_y;
            } else if (g.map) {
                t = g.map->at(col, row);
                if (tiles.anim_flag[t]) t = tiles.anim_phase[static_cast<std::size_t>(phase)][t];
                cls = tiles.tile_class[t];
            }
            // Transparent cells usually expose the static layer as-is. The
            // ring can also retain a patch sampled at a different origin.
            const bool patch = !background || bx != x0 || by != oy - shake;
            if (!patch && cls == assets::kTileTransparent) continue;
            const auto& pixels = tiles.graphic[t].pixels;
            for (int y = y0; y < y1; ++y) {
                u8* dst = &im.at(x0, y);
                const u8* src = pixels.data() + (y - oy) * 16 + (x0 - ox);
                if (layers && layers->mapped_level >= 0 && cls != assets::kTileTransparent) {
                    for (int i = 0; i < count; ++i)
                        if (cls == assets::kTileOpaque || src[i])
                            layers->addresses[y * w + x0 + i] = int(t) * 256 + (y - oy) * 16 + x0 - ox + i;
                }
                if (cls == assets::kTileOpaque) {
                    std::memcpy(dst, src, static_cast<std::size_t>(count));
                    continue;
                }
                if (patch) {
                    const int sy = by + y - oy;
                    if (layers && layers->mapped_level >= 0)
                        for (int i = 0; i < count; ++i)
                            if (cls == assets::kTileTransparent || !src[i])
                                layers->addresses[y * w + x0 + i] =
                                    -2 - backdrop_address(level, bx + i, sy, w, backdrop_left, policy);
                    if (background && bx >= 0 && bx + count <= w && sy >= 0 && sy < kScreenHeight) {
                        std::memcpy(dst, background + sy * w + bx, static_cast<std::size_t>(count));
                    } else {
                        for (int i = 0; i < count; ++i) dst[i] = backdrop(level, bx + i, sy, w, backdrop_left, policy);
                    }
                }
                if (cls != assets::kTileTransparent) {
                    for (int i = 0; i < count; ++i)
                        if (src[i]) dst[i] = src[i];
                }
            }
        }
    }
}

const SpritePosition* position_of(std::span<const SpritePosition> positions, u32 id) {
    for (const SpritePosition& p : positions)
        if (p.id == id) return &p;
    return nullptr;
}

int screen_sprite_offset(const GameplayScene& g, int width, int image_x) {
    // The boss gauge uses screen coordinates within the simulation's aperture.
    return g.world_valid() && g.view_width <= kViewWidth && width > kViewWidth ? image_x : 0;
}

// The place of a sprite: ONE rounding of its anchor's offset from the camera, plus the integer
// offset of its cel from the record position in the discrete view (`hot`: the frame's hot spot,
// FineScroll and ShakeRows). A sprite that does not move therefore keeps
// its recorded place relative to the tiles (present_round(W - c) = W - raster_camera(c)), and
// sprites with equal displacement keep their distance to the pixel.
SpritePlacement place(const GameplayScene& g, const SceneSprite& s, const View& v, std::span<const SpritePosition> positions) {
    SpritePlacement p;
    if (s.screen_space) {
        p.x = p.anchor_x = s.screen_x + screen_sprite_offset(g, v.w, g.camera_x - v.raster_x);
        p.y = p.anchor_y = s.screen_y;
        return p;
    }
    const int hot_x = s.screen_x - (s.world_x - g.camera_x);
    const int hot_y = s.screen_y - (s.world_y - g.camera_y);
    double anchor_wx = s.world_x, anchor_wy = s.world_y;
    if (const SpritePosition* q = position_of(positions, s.id)) {
        anchor_wx = q->x;
        anchor_wy = q->y;
        p.moved = true;
    }
    p.anchor_x = present_round(anchor_wx - v.cam_x);
    p.anchor_y = present_round(anchor_wy - v.cam_y);
    p.x = p.anchor_x + hot_x;
    p.y = p.anchor_y + hot_y;
    return p;
}

// Check the complete recorded pose before the draw loop culls individual cels.
// The rear pass has a different clip, and a dot can divide the regular pass.
std::optional<def::ScenePack::PoseRun> gorilla_run(const GameplayScene& g, const RenderAssets& assets, const Canvas& im,
                                                   const View& view, std::size_t regular,
                                                   std::span<const SpritePosition> positions) {
    if (!im.pack) return {};
    const auto anchor = std::ranges::find(g.sprites, 0, &SceneSprite::gorilla_part);
    if (anchor == g.sprites.end()) return {};
    const auto key = gorilla_key(anchor->gorilla_pose);
    const auto* item = im.pack->pack->replacement(key);
    if (!item) return {};
    constexpr std::array<std::size_t, 5> roles{0, 1, 2, 3, 4};
    std::vector<def::CompositePart> parts;
    for (std::size_t i = 0; i < g.sprites.size(); ++i) {
        const auto& s = g.sprites[i];
        if (s.gorilla_part == 0xff) continue;
        parts.push_back({s.gorilla_part, i, {}, i < regular && s.pass == SpritePass::Normal &&
                        s.gorilla_pose == anchor->gorilla_pose && s.gorilla_mirrored == anchor->gorilla_mirrored});
    }
    if (!parts.empty() && std::ranges::any_of(g.dots, [&](const SceneDot& dot) {
            return dot.before_sprite > parts.front().order && dot.before_sprite <= parts.back().order;
        })) return {};
    const std::array slices{def::CompositeSlice{{key, {double(item->width), double(item->height)}}, roles}};
    const auto plan = def::plan_composite(roles.size(), parts, slices);
    const auto root = place(g, *anchor, view, positions);
    const auto& cel = assets.game->sprites[anchor->frame];
    auto runs = im.pack->pack->pose(plan, {double(root.x + cel.hot_x_for(anchor->mirror)),
                                          double(root.y + cel.height - cel.hot_y)},
                                   anchor->gorilla_mirrored, false);
    return runs.empty() ? std::nullopt : std::optional(runs.front());
}

// Sprites with their dots, foreground, trailing dots: enh_render's passes after the raster.
// A sprite with a presentation position moves by its anchor's displacement.
void draw_objects(const GameplayScene& g, const RenderAssets& a, const View& v,
                  const GameplayRenderOptions& options, Canvas& im) {
    const auto positions = options.positions;
    const int w = v.w, ph = v.ph, raster_x = v.raster_x, raster_y = v.raster_y;
    const int image_x = g.camera_x - raster_x, image_y = g.camera_y - raster_y;
    std::size_t regular = g.sprites.size();
    while (regular && g.sprites[regular - 1].margin_only) --regular;
    const auto whole = gorilla_run(g, a, im, v, regular, positions);
    // Appended margin sources are a rear pass; the original order and dot indices stay intact.
    std::vector<u8> saved;
    std::vector<int> saved_terrain;
    for (int rear = 0; rear < 2; ++rear) {
        const std::size_t begin = rear ? 0 : regular, end = rear ? regular : g.sprites.size();
        for (std::size_t i = begin; i < end; ++i) {
            if (rear) draw_dots(g, i, image_x, image_y, v, im);
            if (rear && whole) {
                const auto action = whole->run.draws.draw(i, true);
                if (action == def::CompositeDraw::replacement) {
                    def::PackUsage::record(whole->run.extent.key, def::PackUse::drawn);
                    im.paint(*whole->image, int(whole->origin.x), int(whole->origin.y),
                             int(whole->run.extent.size.width), int(whole->run.extent.size.height), ph, whole->mirror_x);
                }
                if (action != def::CompositeDraw::original) continue;
            }
            const SceneSprite& s = g.sprites[i];
            Cel cel{};
            if (!cel_for(a, s.frame, cel)) continue;
            const SpritePlacement p = place(g, s, v, positions);
            const int x = p.x, y = p.y;
            std::optional<std::array<int, 4>> exclude;
            if (s.margin_only) exclude = std::array{image_x, image_y, image_x + g.view_width, image_y + g.view_height};
            if (paint_packed_sprite(a, s, cel, x, y, ph, im, exclude)) continue;
            if (x >= w || x + cel.w < 0 || y >= ph || y + cel.h <= 0) continue;
            const auto draw = [&] {
                if (!im.pack && options.decoded_sprites && draw_indexed(s, cel, a.game->sprites, x, y, ph, im)) return;
                draw_sprite(s, cel, x, y, w, ph, im);
            };
            if (!s.margin_only) {
                draw();
                continue;
            }
            // Keep the simulation window's pixels (including a byte-shift carry at its edges):
            // only pixels beyond it belong to this rear pass.
            const int x0 = std::max(image_x, 0), x1 = std::min(image_x + int{g.view_width}, w);
            const int y0 = std::max(image_y, 0), y1 = std::min(image_y + int{g.view_height}, ph);
            const bool window = x0 < x1 && y0 < y1;
            if (window) {
                const int width = x1 - x0;
                saved.resize(std::size_t(width) * (y1 - y0));
                if (im.terrain_sources) saved_terrain.resize(saved.size());
                for (int r = y0; r < y1; ++r) {
                    const int row = r * im.width + x0, save = (r - y0) * width;
                    std::copy_n(im.px + row, width, saved.data() + save);
                    if (im.terrain_sources) std::copy_n(im.terrain_sources + row, width, saved_terrain.data() + save);
                }
            }
            draw();
            if (window) {
                const int width = x1 - x0;
                for (int r = y0; r < y1; ++r) {
                    const int row = r * im.width + x0, save = (r - y0) * width;
                    std::copy_n(saved.data() + save, width, im.px + row);
                    if (im.terrain_sources) std::copy_n(saved_terrain.data() + save, width, im.terrain_sources + row);
                }
            }
        }
    }
    // Foreground requests are world cells. Outside the original window, regenerate the
    // DrawForegroundOverSprites neighbourhood of each listed sprite (inside the window the
    // recorded requests are the truth). With moved sprites the whole neighbourhood is
    // regenerated everywhere and the recorded requests are not replayed: they would leave the
    // graphics at the old position. An interpolating presentation
    // (GameplayRenderOptions::interpolating) does the same in every picture, whether or not a
    // sprite moved in this one: the two rules do not cover the same tiles (the row gate, the
    // partly shown last row and column, large sprites, the widescreen simulation's whole-view
    // list), so alternating between them would make the foreground over a sprite flicker. Drawing
    // every foreground tile of the map instead is not an option: the front graphics of some tiles
    // are not the tile layer's own pixels (level 2 tiles 49, 126, 176; level 8 tiles 102, 103,
    // 104, 122, 124), so a tile that no sprite is near would change.
    const bool moved = !positions.empty();
    const bool regenerate_all = moved || v.interpolating;
    if (g.foreground_enabled && g.map && a.game) {
        // The recorded requests cover the ring's columns, which start at the tile camera: with the
        // modern camera's fine X the partly shown column past them is regenerated.
        const int tile_x = g.camera_x & ~15;
        const ExcludeRect window{true, tile_x, g.camera_y, tile_x + g.view_width, g.camera_y + g.view_height};
        const ExcludeRect none{false, 0, 0, 0, 0};
        const int last_column = backing_end_column(a.level->info.id);
        for (const SceneSprite& s : g.sprites) {
            if (s.screen_space) continue;
            // The world anchor of the presented place (the record position when not moved).
            const SpritePlacement p = place(g, s, v, positions);
            const int ix = p.anchor_x + raster_x, iy = p.anchor_y + raster_y;
            const ExcludeRect& keep = regenerate_all && !s.margin_only ? none : window;
            const int col = floor_div(ix, 16), row = floor_div(iy, 16);
            for (int r = row - 3; r <= row - ((iy % 16) == 0 ? 1 : 0); ++r) {
                for (int c = col - 2; c <= col + 1; ++c) {
                    if (r < 0 || r >= g.map->rows || c < 0 || c >= last_column) continue;
                    const u8 t = g.map->at(c, r);
                    if (a.level->file.tile_props.flags[t] & assets::kTileFlagForeground)
                        front_tile(front_graphic(a, t), c * 16 - raster_x, r * 16 - raster_y, w, ph, im, keep, raster_x, raster_y);
                }
            }
        }
    }
    if (a.game && !regenerate_all) {
        const ExcludeRect none{false, 0, 0, 0, 0};
        // The original image itself (320 columns at the simulation camera): its linear layout.
        const bool original = w == kScreenWidth && raster_x == g.camera_x && raster_y == g.camera_y && (g.camera_x & 15) == 0;
        for (const ForegroundTile& f : g.foreground) {
            if (original) front_tile_linear(front_graphic(a, f.tile), f.column * 16 - raster_x, f.row * 16 - raster_y, ph, im);
            else front_tile(front_graphic(a, f.tile), f.column * 16 - raster_x, f.row * 16 - raster_y, w, ph, im, none, raster_x, raster_y);
        }
    }
    draw_dots(g, regular, image_x, image_y, v, im);
}

// ---- destructive transitions --------------------------------------------------------------------

// Where the original image's cleared runs go in the output. The original image sits at
// (image_x, image_y) in the play field; a run that reaches an edge of the original 320 columns extends to the edge
// of the output (presenter.c "an interval reaching an original edge extends to the view edge").
// HUD rows are only written when the strip is in its original place (320 columns); otherwise
// the HUD is cut by the iris circle instead.
struct SpanTarget {
    Canvas& im;
    int image_x, image_y;
    bool world_hud_rows;   // HudLayout::None: rows 176..199 are play field
    void clear(int row, int x0, int x1) const {
        const bool world = row < kHudTop || world_hud_rows;
        if (!world && im.width != kScreenWidth) return;
        const int y = world ? row + image_y : row;
        const int left = x0 == 0 ? 0 : x0 + (world ? image_x : 0);
        const int right = x1 == kScreenWidth ? im.width : x1 + (world ? image_x : 0);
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

// BlackoutSpan (c/render.c): the head/run/tail byte arithmetic, including the unaligned head's
// over-clear and the run decrement on the aligned head path.
void blackout_span(const SpanTarget& out, u16 x, u16 width, u16 y) {
    if (x >= kScreenWidth || width > kScreenWidth || y >= kScreenHeight) return;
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

// One frame of RunIrisClose's blackout (c/render.c): the 65-point quarter circle walk, then the
// scan from the bottom row with its four mirrored spans per row.
void iris_pass(const SpanTarget& out, const Transition& t, const IrisPass& p) {
    const u8 radius = static_cast<u8>(p.radius);
    const u16 centre_x = static_cast<u16>(t.centre_x), centre_y = static_cast<u16>(t.centre_y), bottom = t.iris_bottom_row;
    // The walk keeps a point only when its row is above the last kept one and the bottom row.
    constexpr u16 kBelowEveryRow = 2000;
    u16 walk_x[65] = {}, walk_y[65] = {};
    int count = 0;
    u16 last_y = kBelowEveryRow;
    for (int a = 0; a <= 64; ++a) {
        // An unsigned 8x8 product, shifted arithmetically by 6, plus the centre in 16 bits.
        const u16 y = static_cast<u16>((static_cast<i16>(kIrisCosine[a] * radius) >> 6) + centre_y);
        if (static_cast<i16>(y) < static_cast<i16>(last_y) && static_cast<i16>(y) < static_cast<i16>(bottom)) {
            last_y = y;
            walk_y[count] = y;
            walk_x[count] = static_cast<u16>((static_cast<i16>(kIrisSine[a] * radius) >> 6) + centre_x);
            ++count;
        }
    }
    int remaining = count, n = 0;
    u16 span_x = centre_x, row = bottom;
    for (;;) {
        const u16 point = n < count ? walk_y[n] : p.stale_row;
        if (point == row) {
            if (--remaining < 0) break;
            span_x = walk_x[n++];
        }
        const u16 right_width = static_cast<u16>(kScreenWidth - span_x);
        blackout_span(out, span_x, right_width, row);
        const u16 mirror = static_cast<u16>((centre_y << 1) - row);
        blackout_span(out, span_x, right_width, mirror);
        const u16 left_width = static_cast<u16>((centre_x << 1) - span_x);
        blackout_span(out, 0, left_width, mirror);
        blackout_span(out, 0, left_width, row);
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

void draw_iris_sprites(const Scene& scene, const RenderAssets& a, int image_x, int image_y, int ph, Canvas& im) {
    const Transition& t = scene.transition;
    const int screen_x = screen_sprite_offset(scene.game, im.width, image_x);
    for (const SceneSprite& s : t.iris_sprites) {
        Cel cel{};
        if (!cel_for(a, s.frame, cel)) continue;
        const int x = s.screen_x + (s.screen_space ? screen_x : image_x);
        const int y = s.screen_y + (s.screen_space ? 0 : image_y);
        if (!paint_packed_sprite(a, s, cel, x, y, ph, im)) draw_sprite(s, cel, x, y, im.width, ph, im);
    }
}

// The original's row (0..175) that play-field row y of a field `ph` rows high stands for: the
// wipes are screen effects, spread over the play field's own rows.
int original_row(int y, int ph) { return static_cast<int>(static_cast<i64>(y) * kPlayRows / ph); }

// (image_x, image_y): the original image's place in the output, its own shake included.
void apply_transition(const Scene& scene, const RenderAssets& a, const GameplayRenderOptions& o, int image_x, int image_y, int ph, Canvas& im) {
    const Transition& t = scene.transition;
    const int w = im.width;
    if (o.transition == TransitionDraw::Off) return;
    if (o.transition == TransitionDraw::Circle) {
        if (t.kind != TransitionKind::Iris) return;
        cut_circle(im, image_x + t.centre_x, image_y + t.centre_y, o.transition_value, 0, im.height);
        draw_iris_sprites(scene, a, image_x, image_y, ph, im);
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
        const double ix = image_x + t.centre_x, iy = image_y + t.centre_y;
        const SpanTarget target{im, image_x, image_y, o.hud == HudLayout::None};
        for (const IrisPass& p : t.iris_passes) iris_pass(target, t, p);
        if (w != kScreenWidth || image_x != 0 || image_y != 0) {
            // Beyond the original image the spans say nothing until they reach an edge: the
            // columns beside it and the play-field rows above and below it follow the published
            // circle (as the smoothed steps do), and so does a moved HUD, which cannot take the
            // original's spans.
            const int top = image_y, bottom = image_y + (o.hud == HudLayout::None ? kScreenHeight : kPlayRows);
            const double r2 = static_cast<double>(t.radius) * t.radius;
            for (int y = 0; y < ph; ++y)
                for (int x = 0; x < w; ++x)
                    if ((x < image_x || x >= image_x + kScreenWidth || y < top || y >= bottom) && (x - ix) * (x - ix) + (y - iy) * (y - iy) > r2) im.at(x, y) = 0;
            if (o.hud != HudLayout::None && w != kScreenWidth) cut_circle(im, ix, iy, t.radius, kHudTop, kScreenHeight);
        }
        draw_iris_sprites(scene, a, image_x, image_y, ph, im);
        break;
    }
    case TransitionKind::StaggeredBlocks: {
        // ClearStaggeredBlocks: band k = rows 10k..10k+9 and 166-10k..175-10k,
        // whole rows of the output where the original image lies.
        const int steps = std::min<int>(t.step, 9);
        for (int k = 0; k < steps; ++k) {
            im.fill_rows(std::max(10 * k + image_y, 0), std::min(10 * k + 10 + image_y, kPlayRows), 0, w);
            im.fill_rows(std::max(166 - 10 * k + image_y, 0), std::min(176 - 10 * k + image_y, kPlayRows), 0, w);
        }
        break;
    }
    case TransitionKind::ColumnReveal: {
        // RevealLevelColumns: step k copied columns 10-k and 10+k; column 0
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
    return {raster_camera(o.camera_x), raster_camera(o.camera_y)};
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

void render_gameplay(const Scene& scene, const RenderAssets& assets, const GameplayRenderOptions& options, IndexedFrame& out,
                     GameplayLayers* layers) {
    const int w = std::max(options.width, kScreenWidth);
    out.resize(w, kScreenHeight);
    out.palette = scene.palette;
    out.blank = scene.blank;
    if (scene.kind != SceneKind::Gameplay || !assets.game || !assets.level || !assets.sprites) return;
    const GameplayScene& g = scene.game;
    Canvas im{out.pixels.data(), w, kScreenHeight};
    const int ph = options.hud == HudLayout::None ? kScreenHeight : kPlayRows;
    // The presentation camera, its raster, and the original image's place in the output.
    const View v = make_view(g, options, w, ph);
    const int image_x = g.camera_x - v.raster_x;
    const int image_y = g.camera_y - v.raster_y;
    if (g.world_valid()) {
        const int backdrop_left = options.backdrop_left.value_or((w - kScreenWidth) / 2);
        draw_tiles(g, assets, v.raster_x, v.raster_y, w, ph, backdrop_left, options.backdrop, im, layers);
    }
    if (layers && layers->pack.pack && !scene.blank) {
        layers->pack.reset(out.pixels.size());
        im.pack = &layers->pack;
        if (layers->mapped_level >= 0) im.terrain_sources = layers->addresses.data();
    }
    if (!g.world_valid()) draw_panel(g, assets, image_x, image_y, im);
    if (!im.pack && layers && layers->mapped_level >= 0) {
        // Probe both bit patterns so a sprite of the same colour as the tile
        // still masks it. OR dots and the original byte-mask blits are retained.
        for (u8 seed : {u8{0}, u8{255}}) {
            layers->coverage.assign(out.pixels.size(), seed);
            Canvas mask{layers->coverage.data(), w, kScreenHeight};
            draw_objects(g, assets, v, options, mask);
            apply_transition(scene, assets, options, image_x, image_y, ph, mask);
            for (std::size_t i = 0; i < layers->coverage.size(); ++i)
                if (layers->coverage[i] != seed) layers->addresses[i] = -1;
        }
    }
    draw_objects(g, assets, v, options, im);
    if (options.hud != HudLayout::None) {
        u8* strip = &im.at(0, kHudTop);
        const auto size = static_cast<std::size_t>(w) * kHudHeight;
        if (!im.pack && layers && layers->hud.size() == size && layers->layout == options.hud && same_hud(layers->strip, g.hud)) {
            std::memcpy(strip, layers->hud.data(), size);
        } else {
            draw_hud(g.hud, assets, kHudTop, options.hud, im);
            if (layers) {
                // Save before a transition can cover part of the strip.
                layers->hud.assign(strip, strip + size);
                layers->layout = options.hud;
                layers->strip = g.hud;
            }
        }
    }
    apply_transition(scene, assets, options, image_x, image_y, ph, im);
}

void render_faithful(const Scene& scene, const RenderAssets& assets, IndexedFrame& out, GameplayLayers* layers) {
    if (scene.kind == SceneKind::Screen) {
        render_screen(scene, assets, out, layers ? &layers->pack : nullptr);
        return;
    }
    render_gameplay(scene, assets, GameplayRenderOptions{}, out, layers);
}

}  // namespace pre2::render
