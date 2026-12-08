// pre2-render-probe: development aid. Builds a synthetic gameplay Scene for one level straight
// from its LevelAssets (tile window from the map at a camera position, animation phase 0, a few
// sprites in every pass mode, dots, foreground, a HUD), renders it with render_faithful and writes
// a PNG.
//
//   pre2-render-probe <game folder> <level 0..15> <out.png> [col row] [mode]
//   mode: world | iris:N | stagger:N | reveal:N | tally      (default world)
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>
#include <string>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "game/scene.hpp"
#include "render/faithful.hpp"

using namespace pre2;

namespace {

// ---- minimal PNG (stored deflate) ---------------------------------------------------------------

u32 crc32(const u8* p, std::size_t n, u32 c = 0) {
    c = ~c;
    for (std::size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}
void put32(std::vector<u8>& v, u32 x) {
    for (int s = 24; s >= 0; s -= 8) v.push_back(static_cast<u8>(x >> s));
}
void chunk(std::vector<u8>& out, const char* type, const std::vector<u8>& data) {
    put32(out, static_cast<u32>(data.size()));
    std::vector<u8> body(type, type + 4);
    body.insert(body.end(), data.begin(), data.end());
    out.insert(out.end(), body.begin(), body.end());
    put32(out, crc32(body.data(), body.size()));
}
bool write_png(const char* path, int w, int h, const std::vector<u32>& xrgb) {
    std::vector<u8> raw;
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        for (int x = 0; x < w; ++x) {
            const u32 c = xrgb[static_cast<std::size_t>(y * w + x)];
            raw.push_back(static_cast<u8>(c >> 16));
            raw.push_back(static_cast<u8>(c >> 8));
            raw.push_back(static_cast<u8>(c));
        }
    }
    std::vector<u8> z = {0x78, 0x01};
    for (std::size_t at = 0; at < raw.size() || at == 0;) {
        const std::size_t n = raw.size() - at < 65535 ? raw.size() - at : 65535;
        z.push_back(at + n == raw.size() ? 1 : 0);
        z.push_back(static_cast<u8>(n));
        z.push_back(static_cast<u8>(n >> 8));
        z.push_back(static_cast<u8>(~n));
        z.push_back(static_cast<u8>(~n >> 8));
        z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(at), raw.begin() + static_cast<std::ptrdiff_t>(at + n));
        at += n;
        if (n == 0) break;
    }
    u32 a = 1, b = 0;
    for (u8 v : raw) {
        a = (a + v) % 65521;
        b = (b + a) % 65521;
    }
    put32(z, (b << 16) | a);
    std::vector<u8> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<u8> ihdr;
    put32(ihdr, static_cast<u32>(w));
    put32(ihdr, static_cast<u32>(h));
    ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});
    chunk(png, "IHDR", ihdr);
    chunk(png, "IDAT", z);
    chunk(png, "IEND", {});
    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    const bool ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
    return std::fclose(f) == 0 && ok;
}

// ---- the synthetic scene ----------------------------------------------------------------------

// A sprite placed as draw_object places it (rendering.md 3.3).
SceneSprite place(const assets::SpriteSheet& sheet, u16 slot, u16 frame, bool mirror, SpritePass pass, int wx, int wy,
                  const GameplayScene& g) {
    const assets::SpriteFrame& f = sheet[frame];
    SceneSprite s;
    s.slot = slot;
    s.gen = 1;
    s.id = sprite_id(1, slot);
    s.frame = frame;
    s.mirror = mirror;
    s.pass = pass;
    s.world_x = static_cast<i16>(wx);
    s.world_y = static_cast<i16>(wy);
    s.screen_x = static_cast<i16>(wx - f.hot_x_for(mirror) - g.camera_x);
    s.screen_y = static_cast<i16>(wy + f.hot_y + g.shake_rows - g.camera_y - f.height);
    return s;
}

void hud(GameplayScene& g) {
    HudStrip& h = g.hud;
    h.draw(HudArt::Background, 0, 0, 0);
    h.draw(HudArt::Glyph, 3, 40, 9);                       // lives
    const char* score = "012345";
    for (int i = 0; i < 6; ++i) h.draw(HudArt::Glyph, static_cast<u8>(score[i] - '0'), 72 + 16 * i, 9);
    h.draw(HudArt::Glyph, 0, 72 + 96, 9);                  // the fixed trailing 0
    h.draw(HudArt::Glyph, 10, 200, 9);                     // energy: two full pips, one empty
    h.draw(HudArt::Glyph, 10, 216, 9);
    h.draw(HudArt::Glyph, 11, 232, 9);
    h.draw(HudArt::BonusBox, 0, 264, 0);
    const int letter_x[5] = {264, 272, 280, 288, 296}, letter_y[5] = {6, 2, 8, 5, 3};   // BonusLetterPositions
    for (int i = 0; i < 5; i += 2) h.draw(HudArt::Glyph, static_cast<u8>(12 + i), letter_x[i], letter_y[i]);
}

void text(GameplayScene& g, const char* s, int x, int y) {
    for (; *s; ++s, x += 16)
        if (*s != ' ') g.panel.push_back(PanelGlyph{HudArt::SpriteGlyph, static_cast<u8>(*s - 0x41), static_cast<i16>(x), static_cast<i16>(y)});
}

// Every frame, both mirror states, all three passes, aligned/shifted/clipped positions: the
// blitter against a naive compositor (Normal: covered pixels replaced; Black: cleared; Flash:
// 15). A mirrored draw reads whole bytes reversed, so its padding bits come first (the image
// starts 8*row_bytes - width pixels right of the frame's left edge). Clipped flash with a
// vertical clip reads misaligned blocks (quirk) and is not compared. Returns mismatching draws.
int selftest(const assets::LevelAssets& level, const assets::GameAssets& game, const render::SpriteSource& sprites) {
    const render::RenderAssets ra{&game, &level, &sprites};
    int bad = 0, total = 0;
    const int xs[] = {-30, -9, -1, 0, 3, 7, 101, 290, 299, 304, 313, 319};
    const int ys[] = {-7, 40, 160};
    for (std::size_t f = 0; f < game.sprites.size(); ++f) {
        const assets::SpriteFrame& fr = game.sprites[f];
        if (!fr.width || !fr.height) continue;
        const int pad = 8 * fr.row_bytes() - fr.width;
        for (int mirror = 0; mirror < 2; ++mirror)
            for (int pass = 0; pass < 3; ++pass)
                for (int x : xs)
                    for (int y : ys) {
                        const bool vclip = y < 0 || y + fr.height > kViewHeight;
                        if (pass == 2 && vclip && (x < 0 || x / 8 + fr.row_bytes() >= 40)) continue;
                        Scene scene;
                        scene.kind = SceneKind::Gameplay;
                        scene.game.surface = Surface::Cleared;
                        SceneSprite s;
                        s.frame = static_cast<u16>(f);
                        s.mirror = mirror != 0;
                        s.pass = static_cast<SpritePass>(pass);
                        s.screen_x = static_cast<i16>(x);
                        s.screen_y = static_cast<i16>(y);
                        scene.game.sprites.push_back(s);
                        // A background pattern under the sprite: dots before the sprite, on a grid
                        // sparse enough for the dot capacity.
                        const int grid = 1 + (fr.height * (8 * fr.row_bytes() + 16)) / static_cast<int>(kMaxSceneDots);
                        const auto in_grid = [&](int px, int py) { return (px % grid) == 0 && (py % grid) == 0; };
                        for (int py = std::max(y, 0); py < std::min(y + fr.height, kViewHeight); ++py)
                            for (int px = std::max(x - 8, 0); px < std::min(x + 8 * fr.row_bytes() + 8, 320); ++px)
                                if (in_grid(px, py)) scene.game.dots.push_back(SceneDot{static_cast<i16>(px), static_cast<i16>(py), static_cast<u8>(((px ^ py) & 15) | 1),
                                                                   DotKind::Particle, 0});
                        render::IndexedFrame out;
                        render::render_faithful(scene, ra, out);
                        bool ok = true;
                        for (int py = 0; py < kViewHeight && ok; ++py)
                            for (int px = 0; px < 320; ++px) {
                                u8 expect = 0;
                                if (py >= std::max(y, 0) && py < std::min(y + fr.height, kViewHeight) && px >= std::max(x - 8, 0) &&
                                    px < std::min(x + 8 * fr.row_bytes() + 8, 320) && in_grid(px, py))
                                    expect = static_cast<u8>(((px ^ py) & 15) | 1);
                                const int sx = px - x, sy = py - y;
                                if (sy >= 0 && sy < fr.height && sx >= 0 && sx < 8 * fr.row_bytes()) {
                                    const int src = mirror ? 8 * fr.row_bytes() - 1 - sx : sx;
                                    const u8 c = src < fr.width ? fr.at(src, sy) : u8{0};
                                    if (c) expect = pass == 0 ? u8{0} : pass == 2 ? u8{15} : c;
                                }
                                if (out.at(px, py) != expect) {
                                    if (bad < 3) std::printf("    pixel (%d,%d) got %d expected %d\n", px, py, out.at(px, py), expect);
                                    ok = false;
                                    break;
                                }
                            }
                        ++total;
                        if (!ok && ++bad <= 10)
                            std::printf("  mismatch: frame %zu %dx%d mirror %d pass %d at (%d,%d) pad %d\n", f, fr.width, fr.height, mirror, pass, x, y, pad);
                    }
    }
    std::printf("selftest: %d of %d sprite draws differ from the naive compositor\n", bad, total);
    return bad;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: %s <game folder> <level 0..15> <out.png> [col row] [world|iris:N|stagger:N|reveal:N|tally]\n", argv[0]);
        return 2;
    }
    try {
        assets::FolderSource source(argv[1]);
        assets::AssetStore store(source);
        const int level_id = std::atoi(argv[2]);
        const assets::LevelAssets level = store.load_level(level_id);
        const assets::GameAssets& game = store.assets();
        const render::SpriteSource sprites(game.sprites);

        const int rows = level.file.map_rows;
        int col = level.file.header.start_x / 16 - 10, row = level.file.header.start_y / 16 - 8;
        if (argc >= 6) {
            col = std::atoi(argv[4]);
            row = std::atoi(argv[5]);
        }
        col = std::max(0, std::min(col, 236));
        row = std::max(0, std::min(row, std::max(rows - 12, 0)));
        const std::string mode = argc >= 7 ? argv[6] : "world";
        const int mode_n = mode.find(':') != std::string::npos ? std::atoi(mode.c_str() + mode.find(':') + 1) : 0;
        if (mode == "selftest") return selftest(level, game, sprites) ? 1 : 0;

        Scene scene;
        scene.kind = SceneKind::Gameplay;
        scene.level = static_cast<u8>(level_id);
        scene.level_epoch = 1;
        for (std::size_t i = 0; i < level.info.palette.size() && i < 256; ++i) scene.palette[i] = level.info.palette[i];
        GameplayScene& g = scene.game;
        g.surface = Surface::World;
        g.camera_x = col * 16;
        g.camera_y = row * 16;
        g.foreground_enabled = true;

        auto map = std::make_shared<MapSnapshot>();
        map->rows = rows;
        for (int r = 0; r < rows; ++r) {
            auto line = std::make_shared<MapSnapshot::Row>();
            for (int c = 0; c < 256; ++c) (*line)[static_cast<std::size_t>(c)] = level.file.map[static_cast<std::size_t>(r * 256 + c)];
            map->row.push_back(line);
        }
        g.map = map;
        // The window as EnterLevelView + RedrawOverlayTiles leave it with animation phase 0.
        for (int r = 0; r < kPaintRows; ++r) {
            for (int c = 0; c < kPaintColumns; ++c) {
                if (row + r >= rows) continue;
                u8 t = map->at(col + c, row + r);
                if (level.tiles.anim_flag[t]) t = level.tiles.anim_phase[0][t];
                TilePaint& p = g.paints[static_cast<std::size_t>(r * kPaintColumns + c)];
                p.valid = true;
                p.tile = t;
                p.tile_class = level.tiles.tile_class[t];
                p.backdrop_x = static_cast<i16>(16 * c);
                p.backdrop_y = static_cast<i16>(16 * r);
            }
        }

        // Sprites: slot order 115 -> 0, every pass mode, a mirror, clips at both edges.
        const int bx = g.camera_x, by = g.camera_y;
        g.sprites.push_back(place(game.sprites, 30, 0x64, false, SpritePass::Normal, bx + 2, by + 150, g));    // clipped left
        g.sprites.push_back(place(game.sprites, 29, 0x62, false, SpritePass::Normal, bx + 318, by + 120, g));  // clipped right
        g.sprites.push_back(place(game.sprites, 28, 0x68, false, SpritePass::Flash, bx + 120, by + 60, g));
        g.sprites.push_back(place(game.sprites, 27, 0x6E, false, SpritePass::Black, bx + 150, by + 60, g));
        g.sprites.push_back(place(game.sprites, 26, 0x6F, false, SpritePass::Normal, bx + 180, by + 60, g));
        g.sprites.push_back(place(game.sprites, 2, 0x0D, true, SpritePass::Normal, bx + 200, by + 120, g));    // mirrored
        g.sprites.push_back(place(game.sprites, 1, 0x0D, false, SpritePass::Normal, bx + 160, by + 120, g));   // the player
        for (int i = 0; i < 8; ++i)
            g.dots.push_back(SceneDot{static_cast<i16>(100 + 6 * i), static_cast<i16>(30), 15, DotKind::Particle, 0});
        for (int i = 0; i < 8; ++i)
            g.dots.push_back(SceneDot{static_cast<i16>(100 + 6 * i), static_cast<i16>(34), 14, DotKind::Firefly,
                                      static_cast<u16>(g.sprites.size())});
        // Foreground requests for every foreground cell of the window.
        for (int r = 0; r < 11; ++r)
            for (int c = 0; c < kPaintColumns; ++c) {
                if (row + r >= rows) continue;
                const u8 t = map->at(col + c, row + r);
                if (level.file.tile_props.flags[t] & assets::kTileFlagForeground)
                    g.foreground.push_back(ForegroundTile{static_cast<u8>(col + c), static_cast<u8>(row + r), t});
            }
        hud(g);

        Transition& t = scene.transition;
        if (mode.rfind("iris", 0) == 0) {
            // RunIrisClose's schedule; the published image holds the frames of the same parity.
            const SceneSprite player = g.sprites[g.sprites.size() - 1];
            t.kind = TransitionKind::Iris;
            t.centre_x = static_cast<i16>(player.world_x - g.camera_x);
            t.centre_y = static_cast<i16>(player.world_y - g.camera_y - 16);
            t.iris_bottom_row = static_cast<u16>(std::max(2 * t.centre_y, 240));
            int radius = 230, speed = 4, counter = 0;
            for (int k = 0; k <= mode_n && radius > 0; ++k) {
                if ((mode_n - k) % 2 == 0) t.iris_passes.push_back(IrisPass{static_cast<u16>(radius), 0});
                t.radius = static_cast<i16>(radius);
                t.step = static_cast<u16>(k);
                if (++counter >= 20) {
                    counter = 0;
                    ++speed;
                }
                radius -= speed;
            }
            t.iris_sprites.push_back(player);
        } else if (mode.rfind("stagger", 0) == 0) {
            t.kind = TransitionKind::StaggeredBlocks;
            t.step = static_cast<u16>(mode_n);
            t.steps = 9;
        } else if (mode.rfind("reveal", 0) == 0) {
            t.kind = TransitionKind::ColumnReveal;
            t.step = static_cast<u16>(mode_n);
            t.steps = 10;
        } else if (mode == "tally") {
            GameplayScene c;
            c.surface = Surface::Cleared;
            text(c, "SCORE", 0, 14);
            for (int i = 0; i < 7; ++i)
                c.panel.push_back(PanelGlyph{HudArt::Digit, static_cast<u8>(i == 6 ? 0 : i + 1), static_cast<i16>(96 + 16 * i), 14});
            text(c, "LEVEL COMPLETED", 0, 26);
            c.panel.push_back(PanelGlyph{HudArt::Digit, 8, 256, 26});
            c.panel.push_back(PanelGlyph{HudArt::Digit, 5, 272, 26});
            c.panel.push_back(PanelGlyph{HudArt::SpriteGlyph, 0x1A, 288, 26});
            c.sprites.push_back(place(game.sprites, 4, 0x6A, false, SpritePass::Normal, 0x99, 0x9B, c));
            c.sprites.push_back(place(game.sprites, 3, 0x62, false, SpritePass::Normal, 0x99, 0x94, c));
            c.sprites.push_back(place(game.sprites, 2, 0x64, false, SpritePass::Normal, 0x99, 0xAF, c));
            c.sprites.push_back(place(game.sprites, 1, 0x0D, false, SpritePass::Normal, 0x3C, 0xAF, c));
            g = c;
        }

        const render::RenderAssets ra{&game, &level, &sprites};
        render::IndexedFrame frame;
        render::render_faithful(scene, ra, frame);
        render::IndexedFrame again;
        render::render_faithful(scene, ra, again);
        if (again.pixels != frame.pixels) {
            std::fprintf(stderr, "render is not repeatable\n");
            return 1;
        }
        std::vector<u32> xrgb(frame.pixels.size());
        render::to_xrgb(frame, xrgb);
        if (!write_png(argv[3], frame.width, frame.height, xrgb)) {
            std::fprintf(stderr, "cannot write %s\n", argv[3]);
            return 1;
        }
        for (const SceneSprite& s : g.sprites)
            std::printf("  slot %3u frame %3u %dx%d at (%d,%d)%s pass %d\n", s.slot, s.frame, game.sprites[s.frame].width,
                        game.sprites[s.frame].height, s.screen_x, s.screen_y, s.mirror ? " mirrored" : "", static_cast<int>(s.pass));
        std::printf("level %d camera (%d,%d) mode %s: %zu sprites, %zu foreground, %zu hud elements -> %s\n", level_id, col, row,
                    mode.c_str(), g.sprites.size(), g.foreground.size(), g.hud.elements.size(), argv[3]);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 0;
}
