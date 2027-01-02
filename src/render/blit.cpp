#include "render/blit.hpp"
#include <definitive/palette.hpp>

#include <algorithm>
#include <vector>

#include "assets/font.hpp"
#include "game/sprite_animation.hpp"
#include <definitive/catalog.hpp>

namespace pre2::render {

namespace {

constexpr unsigned kHudStripRowBytes = kScreenWidth / 8;
constexpr unsigned kHudStripRows = 23;
// BlitHudSpriteGlyph draws sprite frame F1h + (i8)index, a letter of the sprite font (the
// tally's '%' is index 26, after 'Z').
constexpr int kHudSpriteGlyphFrame = 0xF1;
constexpr unsigned kColourPlanes = 4;
constexpr u8 kAllPlanes = 15;   // colour 15: every plane bit

// The byte with its pixels in the opposite order (a mirrored sprite reads its rows backwards).
u8 mirror_bits(u8 b) {
    b = static_cast<u8>((b >> 4) | (b << 4));
    b = static_cast<u8>(((b & 0xCC) >> 2) | ((b & 0x33) << 2));
    return static_cast<u8>(((b & 0xAA) >> 1) | ((b & 0x55) << 1));
}
u8 rotate_right(u8 b, unsigned n) { return static_cast<u8>((b >> n) | (b << ((8 - n) & 7))); }

// The source offset `bytes` further along a row (backwards when mirrored), wrapping at 64 KiB.
u16 step_source(u16 offset, bool mirror, int bytes) { return static_cast<u16>(offset + (mirror ? -bytes : bytes)); }

// The pixels of one mask byte at x..x+7 of row y: `clear` ANDs `colour` out of them, otherwise
// it is ORed in. Pixels outside the drawable area are left alone.
void plot_byte(Canvas& canvas, int width, int height, int x, int y, u8 mask, u8 colour, bool clear) {
    if (y < 0 || y >= height) return;
    if (const auto& clip = canvas.sprite_exclusion; clip && y >= (*clip)[1] && y < (*clip)[3]) {
        const int from = std::clamp((*clip)[0] - x, 0, 8);
        const int to = std::clamp((*clip)[2] - x, 0, 8);
        mask &= static_cast<u8>((0xff << (8 - from)) | (0xff >> to));
    }
    for (int i = 0; i < 8; ++i) {
        if (!(mask & (0x80 >> i)) || x + i < 0 || x + i >= width) continue;
        u8& p = canvas.at(x + i, y);
        p = clear ? static_cast<u8>(p & ~colour) : static_cast<u8>(p | colour);
    }
}

// Where and how one sprite's rows are drawn.
struct PassLayout {
    bool mirror = false;
    int shift = 0;            // pixels the bytes move right inside their byte column (x mod 8)
    int left_x = 0;           // left pixel of the first drawn byte column
    int top = 0;              // first drawn row
    int rows = 0;             // drawn rows
    int visible_bytes = 0;    // bytes of a row that are drawn
    bool clipped = false;     // cut at the left or right edge
    int left_cut = 0;         // bytes cut at the left edge
    int right_cut = 0;        // bytes cut at the right edge
};

// One mask or colour-plane pass over the drawn rows (DrawSpriteStraight / DrawSpriteMirrored),
// starting at source offset `source`; returns the offset where it stopped. A shifted or clipped
// row carries each byte's low bits into the next byte column.
u16 draw_pass(const Cel& cel, u16 source, const PassLayout& l, bool clear, u8 colour, Canvas& canvas, int width, int height) {
    const u8 stay_mask = static_cast<u8>(0xFFu << l.shift), carry_mask = static_cast<u8>(~stay_mask);
    const auto next_byte = [&] {
        const u8 b = cel.byte(source);
        source = step_source(source, l.mirror, 1);
        return l.mirror ? mirror_bits(b) : b;
    };
    const auto shifted = [&](u8 b) { return rotate_right(b, static_cast<unsigned>(l.shift)); };
    for (int row = 0; row < l.rows; ++row) {
        const int y = l.top + row;
        int x = l.left_x;
        if (!l.clipped && !l.shift) {
            for (int i = 0; i < l.visible_bytes; ++i, x += 8) plot_byte(canvas, width, height, x, y, next_byte(), colour, clear);
        } else {
            int bytes_left = l.visible_bytes;
            u8 carry = 0;
            if (l.clipped && l.left_cut) {
                // The last byte cut at the left edge only carries its low bits in.
                source = step_source(source, l.mirror, l.left_cut - 1);
                carry = static_cast<u8>(next_byte() & carry_mask);
            } else {
                const u8 b = next_byte();
                plot_byte(canvas, width, height, x, y, shifted(static_cast<u8>(b & stay_mask)), colour, clear);
                x += 8;
                carry = static_cast<u8>(b & carry_mask);
                --bytes_left;
            }
            while (bytes_left-- > 0) {
                const u8 b = next_byte();
                plot_byte(canvas, width, height, x, y, shifted(static_cast<u8>((b & stay_mask) | carry)), colour, clear);
                x += 8;
                carry = static_cast<u8>(b & carry_mask);
            }
            // Right clipping suppresses the carry write; a left-only clip keeps it.
            plot_byte(canvas, width, height, x, y, l.clipped && !l.left_cut ? u8{0} : shifted(carry), colour, clear);
        }
        if (l.mirror) source = static_cast<u16>(source + (l.clipped ? cel.row + cel.row - l.right_cut : 2 * l.visible_bytes));
        else if (l.clipped) source = static_cast<u16>(source + l.right_cut);
    }
    return source;
}

}  // namespace

void Canvas::fill_rows(int y0, int y1, int x0, int x1) {
    y0 = std::max(y0, 0);
    y1 = std::min(y1, height);
    x0 = std::max(x0, 0);
    x1 = std::min(x1, width);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) at(x, y) = 0;
}

const def::Image* Canvas::replacement(std::uint64_t key, int w, int h, std::uint64_t place,
                                      std::optional<def::AnimationPhase> phase) const {
    if (!pack) return nullptr;
    return pack->pack->frame(key, w, h, phase, pack->seconds, place);
}

void Canvas::paint(const def::Image& art, int x, int y, int w, int h, int bottom, ArtKind kind, bool mirror,
                   std::optional<std::array<int, 4>> exclude) {
    // Keep a logical cell even when only some of its eventual HD pixels are opaque.
    def::place_art(width, std::min(bottom, height), {x, y, w, h, w, h}, w, h,
        [&](std::size_t pixel, int sx, int sy) {
            if (exclude && x + sx >= (*exclude)[0] && y + sy >= (*exclude)[1] &&
                           x + sx < (*exclude)[2] && y + sy < (*exclude)[3])
                return;
            pack->put(static_cast<int>(pixel), art, sx, sy, w, h, kind, mirror);
        });
}

bool cel_for(const RenderAssets& assets, u16 frame, Cel& out) {
    if (!assets.sprites || frame >= assets.sprites->frame_count()) return false;
    out.source = assets.sprites;
    out.frame = frame;
    out.w = assets.sprites->width(frame);
    out.h = assets.sprites->height(frame);
    out.row = assets.sprites->row_bytes(frame);
    return true;
}

bool paint_packed_sprite(const RenderAssets& assets, const SceneSprite& sprite, const Cel& cel,
                         int x, int y, int bottom, Canvas& canvas, std::optional<std::array<int, 4>> exclude) {
    if (!canvas.pack || sprite.pass != SpritePass::Normal) return false;
    if (const auto phase = player_clip_phase(sprite.player_clip_start, sprite.player_clip_frame)) {
        if (const auto* item = canvas.pack->pack->replacement(phase->clip)) {
            if (const auto* image = canvas.replacement(phase->clip, item->width, item->height, sprite.slot, phase)) {
                const auto& original = assets.game->sprites[sprite.frame];
                const def::Point2 root{double(x + original.hot_x_for(sprite.mirror)), double(y + cel.h - original.hot_y)};
                const auto origin = def::extent_origin({phase->clip, {double(item->width), double(item->height)},
                    {double(item->pivot_x), double(item->pivot_y)}}, root, sprite.mirror, false);
                canvas.paint(*image, int(origin.x), int(origin.y), item->width, item->height, bottom, ArtKind::Sprite, sprite.mirror, exclude);
                return true;
            }
        }
    }
    const auto* image = sprite.gorilla_part == 0xff ? nullptr :
        canvas.replacement(gorilla_part_key(sprite.gorilla_part, sprite.frame), cel.w, cel.h, sprite.slot);
    if (!image) image = canvas.replacement(sprite.frame, cel.w, cel.h, sprite.slot);
    if (!image) return false;
    canvas.paint(*image, x, y, cel.w, cel.h, bottom, ArtKind::Sprite, sprite.mirror, exclude);
    return true;
}

void draw_sprite(const SceneSprite& sprite, const Cel& cel, int x, int y, int width, int height, Canvas& canvas) {
    if (!cel.row || !cel.h || x >= width || x + cel.w < 0 || y >= height || y + cel.h <= 0) return;
    PassLayout l;
    l.mirror = sprite.mirror;
    l.rows = cel.h;
    l.visible_bytes = cel.row;
    int start = 0;     // source offset of the first drawn row
    int skipped = 0;   // bytes of the rows cut above and below: from one plane's drawn rows to the next's
    if (y < 0) {
        l.rows += y;
        start = -y * cel.row;
        skipped = start;
        y = 0;
    }
    if (y + l.rows > height) {
        skipped += (y + l.rows - height) * cel.row;
        l.rows = height - y;
    }
    l.top = y;
    l.left_x = floor_div(x, 8) * 8;
    l.shift = x - l.left_x;
    if (x < 0) {
        l.left_cut = -floor_div(x, 8);
        l.visible_bytes -= l.left_cut;
        l.clipped = true;
        l.left_x = 0;
    } else if (l.left_x / 8 + l.visible_bytes >= (width + 7) / 8) {   // equality at the right byte edge selects clipping
        l.right_cut = l.left_x / 8 + l.visible_bytes - (width + 7) / 8;
        l.visible_bytes -= l.right_cut;
        l.clipped = true;
    }
    if (l.visible_bytes < 0 || l.rows <= 0) return;   // a left clip can leave zero whole bytes and still draw the carry
    if (sprite.mirror) start += cel.row - 1;           // a mirrored row is read from its last byte
    u16 source = static_cast<u16>(start);
    const bool flash = sprite.pass == SpritePass::Flash;
    // The mask pass clears the sprite's coverage; an unclipped flash skips it.
    if (!flash || l.clipped) source = draw_pass(cel, source, l, true, kAllPlanes, canvas, width, height);
    if (sprite.pass == SpritePass::Black) return;
    // An unclipped flash ORs the mask in white once. Otherwise the four colour planes follow the
    // mask, one per plane bit; a clipped flash runs them too, from where the clear pass stopped,
    // in white.
    if (flash) source = static_cast<u16>(source - skipped);
    const unsigned passes = flash && !l.clipped ? 1 : kColourPlanes;
    for (unsigned plane = 0; plane < passes; ++plane) {
        source = static_cast<u16>(source + skipped);
        source = draw_pass(cel, source, l, false, flash ? kAllPlanes : static_cast<u8>(1u << plane), canvas, width, height);
    }
}

bool draw_indexed(const SceneSprite& sprite, const Cel& cel, const assets::SpriteSheet& sheet,
                  int x, int y, int height, Canvas& canvas) {
    if (canvas.terrain_sources || !cel.source->linear(cel.frame) || cel.frame >= sheet.frames.size() ||
        !cel.w || !cel.h || height <= 0 || height > canvas.height || canvas.width > 8192) return false;
    const auto& art = sheet.frames[cel.frame];
    if (art.width != cel.w || art.height != cel.h) return false;
    // A clipped flash can read outside its own mask. Keep the original passes
    // even on exact byte-column equality at the right boundary.
    if (sprite.pass == SpritePass::Flash &&
        (x < 0 || x / 8 + cel.row >= (canvas.width + 7) / 8)) return false;
    if (x < -cel.w || x >= canvas.width) return true;
    // The mirrored row includes the transparent padding after its last pixel.
    if (sprite.mirror) x += 8 * cel.row - cel.w;
    if (const auto& clip = canvas.sprite_exclusion; clip &&
        x < (*clip)[2] && x + cel.w > (*clip)[0] && y < (*clip)[3] && y + cel.h > (*clip)[1]) return false;
    def::StampInk ink{0, sprite.mirror, {}, kAllPlanes};
    if (sprite.pass == SpritePass::Black) ink.silhouette = 0;
    if (sprite.pass == SpritePass::Flash) ink.silhouette = kAllPlanes;
    const auto count = static_cast<std::size_t>(canvas.width) * static_cast<std::size_t>(height);
    def::stamp({{canvas.px, count}, canvas.width, height}, x, y, {art.pixels, cel.w, cel.h}, ink);
    return true;
}

u8 hud_pixel(const RenderAssets& assets, HudArt art, u8 index, int x, int y) {
    if (art == HudArt::Clear || x < 0 || y < 0) return 0;
    std::size_t start = 0;   // the art's first plane in its source
    unsigned row_bytes = 0, rows = 0;
    bool sprite = false;
    std::size_t frame = 0;
    switch (art) {
    case HudArt::Background:
        start = assets::kHudStripOffset;
        row_bytes = kHudStripRowBytes;
        rows = kHudStripRows;
        break;
    case HudArt::BonusBox:
        start = assets::kHudBonusOffset;
        row_bytes = kHudStripRowBytes;
        rows = kHudStripRows;
        break;
    case HudArt::Glyph:
        row_bytes = 2;
        rows = 12;
        start = assets::kHudGlyphOffset + index * kColourPlanes * row_bytes * rows;
        break;
    case HudArt::Digit:
        row_bytes = 2;
        rows = 11;
        start = assets::kHudDigitOffset + index * kColourPlanes * row_bytes * rows;
        break;
    case HudArt::SpriteGlyph:
        frame = static_cast<u16>(kHudSpriteGlyphFrame + static_cast<i8>(index));
        if (!assets.sprites || frame >= assets.sprites->frame_count()) return 0;
        sprite = true;
        row_bytes = 2;
        rows = 11;
        start = row_bytes * rows;   // the colour planes follow the frame's mask block
        break;
    case HudArt::Clear: return 0;
    }
    const std::vector<u8>& font = assets.game->font.raw;
    u8 colour = 0;
    for (unsigned plane = 0; plane < kColourPlanes; ++plane) {
        const u16 offset = static_cast<u16>(start + plane * row_bytes * rows + static_cast<unsigned>(y) * row_bytes + static_cast<unsigned>(x) / 8);
        const u8 b = sprite ? assets.sprites->byte(frame, offset) : (offset < font.size() ? font[offset] : u8{0});
        colour = static_cast<u8>(colour | (((b >> (7 - x % 8)) & 1) << plane));
    }
    return colour;
}

void PackRaster::put(int pixel, const def::Image& art, int x, int y, int width, int height, ArtKind kind, bool mirrored) {
    samples.push_back({&art, x, y, width, height, heads[pixel], mirrored, kind});
    heads[pixel] = static_cast<int>(samples.size()) - 1;
    density = std::max(density, art.width() / width);
}

void composite_art(std::span<u32> picture, int width, int height, const def::ArtPlace& place,
                   const def::Image& art, std::span<const def::Color> palette, const def::ColorShift& light) {
    if (light.changes() && art.indices().empty()) {
        def::place_art(width, height, place, art, [&](std::size_t to, def::Color colour, int) {
            picture[to] = def::over_xrgb(light(colour), picture[to]);
        });
        return;
    }
    def::place_art(width, height, place, art, [&](std::size_t to, def::Color colour, int index) {
        if (index >= 0 && !palette.empty()) {
            const auto ink = palette[static_cast<std::size_t>(index)];
            colour = {ink.r, ink.g, ink.b, colour.a};
        }
        picture[to] = def::over_xrgb(colour, picture[to]);
    });
}

void PackRaster::composite(int pixel, int scale, std::span<u32> picture, int width, int height,
                           std::span<const def::Color> palette, const PaintedLight& light) const {
    const int pitch = width / scale, x = pixel % pitch * scale, y = pixel / pitch * scale;
    const auto paint = [&](const auto& self, int node) -> void {
        if (node < 0) return;
        const auto& s = samples[node];
        self(self, s.below);
        composite_art(picture, width, height,
                      {x, y, scale, scale, s.width * scale, s.height * scale, s.x * scale, s.y * scale, s.mirrored},
                      *s.art, palette, light[s.kind]);
    };
    paint(paint, heads[pixel]);
}

}  // namespace pre2::render
