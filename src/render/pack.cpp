#include "render/pack.hpp"
#include "render/frame.hpp"
#include "render/blit.hpp"
#include "render/screens.hpp"
#include "game/boss_internal.hpp"
#include "game/captions.hpp"
#include "game/sprite_animation.hpp"
#include "game/tables/boss.hpp"
#include <definitive/indexed.hpp>

namespace pre2::render {
def::PackCatalog level_pack(std::span<const assets::LevelAssets> levels, const RenderAssets& assets) {
    def::PackCatalog catalog("pre2");
    for (const auto& level : levels) {
        const auto id = unsigned(level.info.id);
        const auto prefix = "level-" + std::to_string(id + 1);
        std::vector<def::Color> palette;
        std::ranges::transform(level.info.palette, std::back_inserter(palette), display_color);
        for (unsigned tile = 0; tile < assets::kTileIdCount; ++tile) {
            if (level.tiles.tile_class[tile] == assets::kTileTransparent) continue;
            const auto& pixels = level.tiles.graphic[tile].pixels;
            std::vector<u8> mask;
            if (level.tiles.tile_class[tile] != assets::kTileOpaque)
                std::ranges::transform(pixels, std::back_inserter(mask), [](u8 pixel) { return pixel == 0; });
            def::PackItem item;
            item.binding = level_tile_key(id, tile);
            item.original_number = tile;
            item.name = prefix + "/terrain/tile-" + std::to_string(tile);
            item.kind = def::PackKind::tile;
            item.where = "Visible level terrain after the native tile animation and clipping";
            item.width = item.height = 16;
            item.frames = {std::make_shared<def::Image>(16, 16, std::vector<u8>(pixels.begin(), pixels.end()),
                                                       palette, std::move(mask))};
            catalog.add(std::move(item));
        }
        const auto& backdrop = level.backdrop;
        if (backdrop.pixels.empty()) continue;
        def::PackItem item;
        item.binding = level_backdrop_key(id);
        item.original_number = level.info.backdrop_id;
        item.name = prefix + "/backdrop";
        item.kind = def::PackKind::layer;
        item.where = "Level backdrop through the original masks, shake and backdrop placement";
        item.width = backdrop.width;
        item.height = backdrop.height;
        item.frames = {std::make_shared<def::Image>(item.width, item.height, backdrop.pixels, palette)};
        catalog.add(std::move(item));
    }
    const auto palette_view = def::ega_palette();
    const std::vector<def::Color> palette(palette_view.begin(), palette_view.end());
    const auto add = [&](std::uint64_t key, std::string name, def::PackKind kind, int original,
                         int w, int h, std::vector<u8> pixels, bool transparent, int px = 0, int py = 0,
                         std::string_view role = {}) {
        if (!w || !h) return;
        def::PackItem item;
        item.binding = key;
        item.name = std::move(name);
        item.kind = kind;
        item.original_number = original;
        item.width = w;
        item.height = h;
        item.pivot_x = px;
        item.pivot_y = py;
        if (!role.empty()) {
            item.owner = "gorilla";
            item.role = role;
        }
        item.where = "Native sprite, pose, or text draw";
        std::vector<u8> mask;
        if (transparent)
            std::ranges::transform(pixels, std::back_inserter(mask), [](u8 pixel) { return pixel == 0; });
        item.frames = {std::make_shared<def::Image>(w, h, std::move(pixels), palette, std::move(mask))};
        catalog.add(std::move(item));
    };
    const auto sprite = [&](std::uint64_t key, std::string name, unsigned frame, std::string_view role = {}) {
        const auto& cel = assets.game->sprites[frame];
        add(key, std::move(name), def::PackKind::image, frame, cel.width, cel.height,
            cel.pixels, true, cel.hot_x, cel.height - cel.hot_y, role);
    };
    for (unsigned frame = 0; frame < assets.game->sprites.size(); ++frame)
        sprite(frame, "actor/cel-" + std::to_string(frame), frame);
    for (const auto& clip : player_clips) {
        const auto start = static_cast<u8>(tables::kAnimSeqPtrTable[index_of(clip.action)].index);
        const auto words = player_clip_frames(start);
        def::PackItem item;
        item.binding = player_clip_key(start);
        item.name = "player/" + std::string(clip.name);
        item.kind = def::PackKind::animation;
        item.original_number = start;
        item.where = "Player body, at the pose chosen by the original animation script";
        int right = 0, bottom = 0;
        for (u16 word : words) {
            const auto& cel = assets.game->sprites[frame_number(word)];
            item.pivot_x = std::max(item.pivot_x, int{cel.hot_x});
            item.pivot_y = std::max(item.pivot_y, cel.height - cel.hot_y);
            right = std::max(right, cel.width - cel.hot_x);
            bottom = std::max(bottom, int{cel.hot_y});
        }
        item.width = item.pivot_x + right;
        item.height = item.pivot_y + bottom;
        for (u16 word : words) {
            const auto& cel = assets.game->sprites[frame_number(word)];
            const int x = item.pivot_x - cel.hot_x, y = item.pivot_y + cel.hot_y - cel.height;
            std::vector<u8> pixels(item.width * item.height), mask(pixels.size());
            for (int row = 0; row < cel.height; ++row)
                std::copy_n(cel.pixels.data() + row * cel.width, cel.width, pixels.data() + (y + row) * item.width + x);
            std::ranges::transform(pixels, mask.begin(), [](u8 pixel) { return pixel == 0; });
            item.frames.push_back(std::make_shared<def::Image>(item.width, item.height, std::move(pixels),
                                                             palette, std::move(mask)));
        }
        if (!item.frames.empty()) catalog.add(std::move(item));
    }
    constexpr std::array hud_names{"strip", "bonus-box", "glyph", "digit", "tally-letter"};
    constexpr std::array hud_counts{1, 1, 17, 10, 27};
    for (unsigned i = 0; i < hud_counts.size(); ++i) {
        const auto art = static_cast<HudArt>(i);
        const int w = HudStrip::art_width(art), h = HudStrip::art_height(art);
        for (int glyph = 0; glyph < hud_counts[i]; ++glyph) {
            std::vector<u8> pixels(w * h);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) pixels[y * w + x] = hud_pixel(assets, art, static_cast<u8>(glyph), x, y);
            add(hud_key(art, glyph), "hud/" + std::string(hud_names[i]) +
                    (hud_counts[i] > 1 ? "-" + std::to_string(glyph) : ""),
                i < 2 ? def::PackKind::image : def::PackKind::glyph, glyph, w, h, std::move(pixels), false);
        }
    }
    for (unsigned glyph = 32; glyph < 127; ++glyph) {
        std::vector<u8> pixels(8 * 12);
        Canvas canvas{pixels.data(), 8, 12};
        credits_cell({static_cast<u8>(glyph), 0, 0}, assets.game->font.raw, 0, canvas);
        add(credits_key(glyph), "credits/glyph-" + std::to_string(glyph), def::PackKind::glyph,
            glyph, 8, 12, std::move(pixels), false);
    }
    for (unsigned glyph = 0; glyph < 36; ++glyph) {
        std::vector<u8> pixels(16 * 12);
        for (int y = 0; y < 12; ++y)
            for (int x = 0; x < 16; ++x) pixels[y * 16 + x] = caption_pixel(*assets.game, glyph, x, y);
        add(caption_key(glyph), "caption/glyph-" + std::to_string(glyph), def::PackKind::glyph,
            glyph, 16, 12, std::move(pixels), true);
    }
    constexpr std::array roles{"anchor", "body", "head", "guard-arm", "strike-arm"};
    for (unsigned op = 0; op < tables::kBossOpTable.size(); ++op) {
        const auto& entry = tables::kBossOpTable[op];
        for (unsigned role = 0; role < roles.size(); ++role) {
            const auto frame = frame_number(entry.frames[role]);
            const auto key = gorilla_part_key(role, frame);
            if (!catalog.find(key))
                sprite(key, "gorilla/" + std::string(roles[role]) + "/cel-" + std::to_string(frame), frame, roles[role]);
        }
        for (const bool lowered : {false, true}) {
            const auto pose = boss_detail::compute_gorilla_pose(static_cast<u8>(op), 0, 0, false, lowered);
            std::array<int, 4> bounds{};
            const auto rectangle = [&](const BossPose& part) {
                const auto& cel = assets.game->sprites[frame_number(part.frame)];
                const int x = part.x - cel.hot_x_for(frame_mirrored(part.frame));
                const int y = part.y + cel.hot_y - cel.height;
                return std::array{x, y, x + cel.width, y + cel.height};
            };
            for (const auto& part : pose) {
                const auto r = rectangle(part);
                for (unsigned i = 0; i < 4; ++i)
                    bounds[i] = i < 2 ? std::min(bounds[i], r[i]) : std::max(bounds[i], r[i]);
            }
            const int w = bounds[2] - bounds[0], h = bounds[3] - bounds[1];
            std::vector<u8> pixels(w * h);
            Canvas canvas{pixels.data(), w, h};
            for (auto slot = entry.slot_part.rbegin(); slot != entry.slot_part.rend(); ++slot) {
                const auto& part = pose[*slot];
                const auto r = rectangle(part);
                SceneSprite s;
                s.frame = frame_number(part.frame);
                s.mirror = frame_mirrored(part.frame);
                Cel cel{};
                if (cel_for(assets, s.frame, cel)) draw_sprite(s, cel, r[0] - bounds[0], r[1] - bounds[1], w, h, canvas);
            }
            add(gorilla_key(op | (lowered ? boss_detail::kLoweredPose : 0)),
                "gorilla/pose-" + std::to_string(op + 1) + (lowered ? "-lowered" : ""),
                def::PackKind::animation, op, w, h, std::move(pixels), true, -bounds[0], -bounds[1], "pose");
        }
    }
    return catalog;
}
}
