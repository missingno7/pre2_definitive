#include "render/pack.hpp"
#include "render/frame.hpp"
#include "render/blit.hpp"
#include "render/screens.hpp"
#include "game/boss_internal.hpp"
#include "game/catalog_content.hpp"
#include "game/levels.hpp"
#include "game/captions.hpp"
#include "game/sprite_animation.hpp"
#include "game/tables/boss.hpp"
#include <definitive/indexed.hpp>

namespace pre2::render {
namespace {
void declare_objects(def::PackCatalog& catalog, const assets::GameAssets& assets) {
    using Source = def::ContentSource;
    for (unsigned i = 0; i < std::size(content::roles); ++i) {
        auto& actor = catalog.objects[content::sprite_role + i];
        actor.name = "actors/" + std::string(content::roles[i]);
        actor.source = Source::rule;
    }
    for (unsigned i = 0; i < std::size(content::creatures); ++i) {
        auto& actor = catalog.objects[content::creature + i];
        actor.name = "creatures/" + std::string(content::creatures[i]);
        actor.source = Source::table;
        for (const auto state : content::creature_states) actor.states.push_back({std::string(state), Source::rule, {}});
    }
    auto& tree = catalog.objects[content::tree];
    tree.name = "bosses/tree";
    tree.source = Source::rule;
    for (const auto state : content::tree_states) tree.states.push_back({std::string(state), Source::rule, {}});

    auto& player = catalog.objects[content::player];
    player.name = "actors/hero";
    player.source = Source::rule;
    player.effects.push_back({"hurt blink", def::EffectKind::Blink});
    player.effects.push_back({"hit flash", def::EffectKind::Hit});
    player.states.push_back({"direct pose", Source::rule, {}});
    player.states.push_back({"null script", Source::rule, content::player_null_look});
    player.looks.emplace(content::player_null_look, def::CatalogLook{"null script", Source::rule, def::CatalogGenerated{}});
    for (const auto& clip : player_clips) {
        const auto start = static_cast<u8>(tables::kAnimSeqPtrTable[index_of(clip.action)].index);
        const auto words = player_clip_frames(start);
        if (words.empty()) continue;
        const auto key = content::player_facing_key(start);
        if (player.looks.contains(key)) continue;
        player.states.push_back({std::string(clip.name), Source::rule, key, {}, {{"cursor start", start}}});
        player.looks.emplace(key, def::CatalogLook{std::string(clip.name), Source::rule,
            def::CatalogDriver{"mirror", 0, 1, {}, {{0, content::player_look(start, false)}, {1, content::player_look(start, true)}}}});
        for (const bool mirror : {false, true}) {
            def::CatalogClip look{def::Playback::Hold, {}};
            for (const auto word : words)
                look.frames.push_back({1, {{frame_number(word), 0, 0, mirror}}});
            player.looks.try_emplace(content::player_look(start, mirror),
                def::CatalogLook{std::string(clip.name) + (mirror ? " left" : " right"), Source::script, std::move(look)});
        }
    }

    auto& gorilla = catalog.objects[content::gorilla];
    gorilla.name = "bosses/gorilla";
    gorilla.source = Source::script;
    gorilla.anchors.emplace("feet", def::Point2{});
    gorilla.effects.push_back({"hit flash", def::EffectKind::Hit});
    gorilla.states.push_back({"unlatched pose", Source::rule, {}});
    const auto frame = [&](u8 byte, bool mirror) {
        const unsigned op = byte & ~boss_detail::kLoweredPose;
        const auto pose = boss_detail::compute_gorilla_pose(static_cast<u8>(op), 0, 0, mirror,
                                                           (byte & boss_detail::kLoweredPose) != 0);
        const auto& order = tables::kBossOpTable[op].slot_part;
        def::CatalogFrame result;
        for (auto part = order.rbegin(); part != order.rend(); ++part) {
            const auto& p = pose[*part];
            const auto cel = frame_number(p.frame);
            const auto& metrics = assets.sprites[cel];
            const bool flip = frame_mirrored(p.frame);
            result.parts.push_back({gorilla_part_key(*part, cel), double(p.x - metrics.hot_x_for(flip)),
                double(p.y + metrics.hot_y - metrics.height), flip, content::gorilla_roles[*part]});
        }
        return result;
    };
    for (const auto& script : content::gorilla_scripts) {
        const unsigned start = script.start.index;
        const auto parent = content::gorilla_facing_key(start);
        gorilla.states.push_back({std::string(script.name), Source::rule, parent, {}, {{"cursor start", int(start)}}});
        gorilla.looks.emplace(parent, def::CatalogLook{std::string(script.name), Source::rule,
            def::CatalogDriver{"mirror", 0, 1, {},
                {{0, content::gorilla_script_key(start, false)}, {1, content::gorilla_script_key(start, true)}}}});
        for (const bool mirror : {false, true}) {
            def::CatalogClip clip{def::Playback::Loop, {}};
            for (auto op : content::gorilla_script(start)) clip.frames.push_back(frame(op, mirror));
            const auto key = content::gorilla_script_key(start, mirror);
            gorilla.looks.emplace(key,
                def::CatalogLook{std::string(script.name) + (mirror ? " right" : " left"), Source::script, std::move(clip)});
        }
    }
    for (unsigned op = 0; op < tables::kBossOpTable.size(); ++op) {
        for (const bool lowered : {false, true})
            for (const bool mirror : {false, true}) {
                const auto byte = static_cast<u8>(op | (lowered ? boss_detail::kLoweredPose : 0));
                gorilla.looks.emplace(content::gorilla_pose_key(byte, mirror),
                    def::CatalogLook{"pose " + std::to_string(op) + (lowered ? " lowered" : "") +
                        (mirror ? " right" : " left"), Source::table, def::CatalogClip{def::Playback::Hold, {frame(byte, mirror)}}});
            }
    }
}

void declare_minotaur(def::PackCatalog& catalog, const assets::LevelAssets& level) {
    using Source = def::ContentSource;
    auto& boss = catalog.objects[content::minotaur];
    boss.name = "bosses/minotaur";
    boss.source = Source::script;
    boss.states = {{"fighting", Source::rule, {}},
        {"defeated", Source::rule, content::minotaur_look(MinotaurPanel::defeated_pose)}};
    const auto declare = [&](u8 pose) {
        const auto key = content::minotaur_look(pose);
        if (boss.looks.contains(key)) return;
        def::CatalogFrame frame;
        const auto start = MinotaurPanel::source_column + pose * MinotaurPanel::columns;
        for (unsigned y = 0; y < MinotaurPanel::rows; ++y)
            for (unsigned x = 0; x < MinotaurPanel::columns; ++x)
                frame.parts.push_back({level_tile_key(kLevelMinotaur, level.file.map[y * assets::kMapColumns + start + x]),
                    double(x * 16), double(y * 16)});
        boss.looks.emplace(key, def::CatalogLook{"panel " + std::to_string(pose), Source::table,
            def::CatalogClip{def::Playback::Hold, {std::move(frame)}}});
    };
    for (const auto byte : tables::kLevel9Scripts)
        if (byte < 0x80) declare(byte);
    declare(MinotaurPanel::defeated_pose);
}
}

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
        if (id == kLevelMinotaur) declare_minotaur(catalog, level);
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
    constexpr auto& roles = content::gorilla_roles;
    for (unsigned op = 0; op < tables::kBossOpTable.size(); ++op) {
        const auto& entry = tables::kBossOpTable[op];
        for (unsigned role = 0; role < std::size(roles); ++role) {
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
    declare_objects(catalog, *assets.game);
    return catalog;
}
}
