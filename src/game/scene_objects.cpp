#include "game/scene.hpp"
#include "game/captions.hpp"
#include "game/catalog_content.hpp"
#include "game/levels.hpp"
#include "game/records.hpp"
#include "game/scene_asset_keys.hpp"
#include "game/sprite_animation.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {
namespace {
constexpr unsigned hud_slot = 0x20000;
constexpr unsigned panel_slot = 0x21000;
constexpr unsigned text_slot = 0x22000;
constexpr unsigned minotaur_slot = 0x24000;
constexpr std::array hud_roles{"hud-lives", "hud-score", "hud-energy", "hud-bonus", "hud-strip"};

std::string_view sprite_role(const SceneSprite& sprite) {
    if (sprite.gorilla_part < std::size(content::gorilla_roles)) return content::gorilla_roles[sprite.gorilla_part];
    if (sprite.burst_pickup) return "burst-pickup";
    if (sprite.slot >= kMarginSlotBase) {
        switch (world_object_kind(sprite.object)) {
        case WorldObjectKind::Pickup: return "pickup";
        case WorldObjectKind::Terrain: return "platform";
        case WorldObjectKind::Spawner: return "creature";
        default: return "margin";
        }
    }
    return content::roles[static_cast<std::size_t>(role_of(sprite.slot).role)];
}

def::VisualId sprite_id(const SceneSprite& sprite) { return {sprite.slot, sprite.gen}; }

def::LogicalSize sprite_size(u16 frame) {
    if (frame >= tables::kFrameMetrics.size()) return {};
    const auto& metrics = tables::kFrameMetrics[frame];
    return {double(metrics.width), double(metrics.height)};
}
}

def::SceneSnapshot Scene::objects() const {
    std::vector<def::VisualObject> objects;
    const bool gameplay = kind == SceneKind::Gameplay;
    const def::Point2 camera = gameplay ? def::Point2{double(game.camera_x), double(game.camera_y)} : def::Point2{};
    const auto add = [&](def::VisualId id, std::uint64_t asset, def::LogicalSize size,
                         def::Point2 position, std::string_view role) -> def::VisualObject& {
        auto& object = objects.emplace_back();
        object.id = id;
        object.asset = asset;
        object.size = size;
        object.position = position;
        object.role = role;
        return object;
    };
    const bool sprite_screen = kind == SceneKind::Screen &&
        (screen.kind == ScreenKind::IntroScene || screen.kind == ScreenKind::GameOver);
    const auto sprites = gameplay || sprite_screen ?
        std::span(game.sprites.begin(), game.sprites.size()) : std::span<const SceneSprite>{};
    const auto player = std::ranges::find_if(sprites, [](const auto& sprite) {
        return sprite.slot == kSlotPlayer;
    });
    const auto publish = [&](const SceneSprite& sprite) -> def::VisualObject& {
        auto& object = add(sprite_id(sprite), sprite.frame, sprite_size(sprite.frame),
            {sprite.screen_x + camera.x, sprite.screen_y + camera.y}, sprite_role(sprite));
        object.effect = sprite.pass;
        object.effect_phase = sprite.effect_phase();
        object.animation = player_clip_phase(sprite.player_clip_start, sprite.player_clip_frame);
        object.authored = sprite.gorilla_part == 0xff ? sprite.object :
            (std::uint64_t{1} << 32) | sprite.gorilla_part;
        object.mirrored = sprite.mirror;
        object.margin_only = sprite.margin_only;
        if (object.size.width > 0) {
            std::uint64_t identity = 0;
            if (sprite.slot == kSlotPlayer) identity = content::player;
            else if (sprite.creature_handler < std::size(content::creatures))
                identity = content::creature + sprite.creature_handler;
            else if (object.role == "boss-part") {
                if (level == kLevelTower) identity = content::tree;
            }
            if (!identity) {
                const auto role = std::ranges::find(content::roles, object.role);
                if (role != std::end(content::roles)) identity = content::sprite_role + (role - content::roles);
            }
            if (identity) {
                auto& instance = object.content.emplace(def::ContentInstance{identity, sprite.frame});
                instance.direction = sprite.mirror ? "left" : "right";
                if (sprite.script_site != 0xffff) instance.script_site = sprite.script_site;
                if (identity == content::tree) instance.state = content::tree_states[sprite.actor_state];
                if (sprite.creature_handler < std::size(content::creatures)) {
                    const unsigned state = sprite.slot >= kMarginSlotBase ? 3 :
                        sprite.actor_state == kCreatureDying ? 2 : sprite.actor_state >= kCreatureCommitted ? 1 : 0;
                    instance.state = content::creature_states[state];
                }
                if (object.animation) {
                    object.animation->clip = content::player_look(sprite.player_clip_start, sprite.mirror);
                    instance.look = content::player_facing_key(sprite.player_clip_start);
                    instance.driver = double(sprite.mirror);
                    const auto clip = std::ranges::find_if(player_clips, [&](const auto& candidate) {
                        return tables::kAnimSeqPtrTable[index_of(candidate.action)].index == sprite.player_clip_start;
                    });
                    if (clip != player_clips.end()) instance.state = clip->name;
                } else if (identity == content::player) instance.state = "direct pose";
            }
        }
        if (sprite.attached && player != sprites.end()) {
            object.owner = object.parent = sprite_id(*player);
            object.position = {double(sprite.screen_x - player->screen_x), double(sprite.screen_y - player->screen_y)};
        }
        return object;
    };
    std::array<const SceneSprite*, kBossPartSlots> gorilla_parts{};
    for (const auto& sprite : sprites) {
        if (sprite.frame >= tables::kFrameMetrics.size()) {
            // The null animation cursor reads outside the sprite bank. The hero still exists.
            if (sprite.slot == kSlotPlayer) {
                auto& object = publish(sprite);
                object.asset = 0;
                object.content = def::ContentInstance{content::player, content::player_null_look, "null script"};
                object.content->script_site = sprite.script_site;
                object.content->direction = sprite.mirror ? "left" : "right";
            }
            continue;
        }
        if (sprite.gorilla_part == 0xff) publish(sprite);
        else gorilla_parts[sprite.slot - kSlotBossPart0] = &sprite;
    }
    if (const auto first = std::ranges::find_if(gorilla_parts, [](auto p) { return p; }); first != gorilla_parts.end()) {
        const auto& sample = **first;
        const auto& metrics = tables::kFrameMetrics[sample.frame];
        const auto hot_x = static_cast<i8>(sample.mirror ? metrics.width - metrics.hot_x : metrics.hot_x);
        const def::Point2 root{double(sample.screen_x + hot_x - sample.world_x + sample.gorilla_root_x),
            double(sample.screen_y - static_cast<i8>(metrics.hot_y) + metrics.height - sample.world_y + sample.gorilla_root_y)};
        const def::VisualId id{content::gorilla_root_slot, sample.gorilla_generation};
        auto& boss = add(id, 0, {}, {root.x + camera.x, root.y + camera.y}, "gorilla");
        const auto code = sample.gorilla_pose & 0x3f;
        const bool mirror = sample.mirror != frame_mirrored(tables::kBossOpTable[code].frames[sample.gorilla_part]);
        auto& instance = boss.content.emplace(def::ContentInstance{content::gorilla,
            content::gorilla_pose_key(sample.gorilla_pose, mirror), "unlatched pose"});
        instance.direction = mirror ? "right" : "left";
        instance.partial_pose = std::ranges::find(gorilla_parts, nullptr) != gorilla_parts.end();
        if (sample.script_site != 0xffff) instance.script_site = sample.script_site;
        const auto script = content::gorilla_script(sample.gorilla_script);
        if (sample.script_site >= sample.gorilla_script &&
            unsigned(sample.script_site - sample.gorilla_script) < script.size() &&
            script[sample.script_site - sample.gorilla_script] == sample.gorilla_pose) {
            instance.look = content::gorilla_facing_key(sample.gorilla_script);
            instance.driver = double(mirror);
            const auto state = std::ranges::find_if(content::gorilla_scripts, [&](const auto& declared) {
                return declared.start.index == sample.gorilla_script;
            });
            if (state != std::end(content::gorilla_scripts)) instance.state = state->name;
            boss.animation = def::AnimationPhase{content::gorilla_script_key(sample.gorilla_script, mirror),
                (sample.script_site - sample.gorilla_script + 0.5) / double(script.size())};
        }
        std::array<const SceneSprite*, kBossPartSlots> by_role{};
        for (auto part : gorilla_parts)
            if (part) by_role[part->gorilla_part] = part;
        for (auto part = gorilla_parts.rbegin(); part != gorilla_parts.rend(); ++part) {
            if (!*part) continue;
            const auto& sprite = **part;
            auto& object = publish(sprite);
            object.owner = id;
            object.asset = gorilla_part_key(sprite.gorilla_part, sprite.frame);
            const auto parent_role = sprite.gorilla_part == 1 ? 0u : 1u;
            const auto* joint = sprite.gorilla_part ? by_role[parent_role] : nullptr;
            object.parent = joint ? sprite_id(*joint) : id;
            const auto target = joint ? def::Point2{double(joint->screen_x), double(joint->screen_y)} : root;
            object.position = {sprite.screen_x - target.x, sprite.screen_y - target.y};
        }
    }
    if (gameplay && game.world_valid() && level == kLevelMinotaur && game.minotaur_panel) {
        const auto panel = *game.minotaur_panel;
        const def::Point2 top{camera.x + panel.column * 16,
                              camera.y + panel.row * 16 - game.fine_scroll + game.shake_rows};
        const def::VisualId id{minotaur_slot, 0};
        unsigned parts = 0;
        for (unsigned y = 0; y < MinotaurPanel::rows; ++y)
            for (unsigned x = 0; x < MinotaurPanel::columns; ++x) {
                if (panel.row + y >= kPaintRows || panel.column + x >= kPaintColumns) continue;
                const auto& cell = game.paints[(panel.row + y) * kPaintColumns + panel.column + x];
                if (!cell.minotaur_panel) continue;
                auto& tile = add({id.slot + 1 + y * MinotaurPanel::columns + x, 0},
                    level_tile_key(level, cell.tile), {16, 16}, {top.x + x * 16, top.y + y * 16}, "panel tile");
                tile.owner = id;
                ++parts;
            }
        if (parts) {
            auto& root = add(id, 0, {}, top, "minotaur");
            root.content = def::ContentInstance{content::minotaur, content::minotaur_look(panel.pose),
                panel.script_site ? "fighting" : "defeated"};
            root.content->script_site = panel.script_site;
            root.content->driver = panel.pose;
            root.content->partial_pose = parts != MinotaurPanel::columns * MinotaurPanel::rows;
        }
    }
    const auto hud_asset = [](HudArt art, u8 index) {
        return (std::uint64_t{1} << 32) | (std::uint64_t{static_cast<u8>(art)} << 8) | index;
    };
    for (unsigned i = 0; (gameplay || sprite_screen) && i < game.hud.elements.size(); ++i) {
        const auto& item = game.hud.elements[i];
        if (item.art == HudArt::Clear) continue;
        add({hud_slot + i, 0}, hud_asset(item.art, item.index),
            {double(HudStrip::art_width(item.art)), double(HudStrip::art_height(item.art))},
            {camera.x + item.x, camera.y + kHudTop + item.y}, hud_roles[static_cast<std::size_t>(item.field)]);
    }
    for (unsigned i = 0; gameplay && i < game.panel.size(); ++i) {
        const auto& item = game.panel[i];
        if (item.art == HudArt::Clear) continue;
        add({panel_slot + i, 0}, hud_asset(item.art, item.index),
            {double(HudStrip::art_width(item.art)), double(HudStrip::art_height(item.art))},
            {camera.x + item.x, camera.y + item.y}, "tally");
    }
    if (kind == SceneKind::Screen && screen.kind == ScreenKind::TextPage)
        for (unsigned i = 0; i < screen.text_count; ++i) {
            const auto& item = screen.text[i];
            add({text_slot + i, 0}, (std::uint64_t{2} << 32) | item.character,
                {8, 12}, {camera.x + item.x, camera.y + item.y}, "credits");
        }
    return {level_epoch, camera, std::move(objects), game.camera_cut != CameraCut::None};
}

std::vector<def::SceneText> Scene::text() const {
    std::vector<def::SceneText> lines;
    const auto append = [&](unsigned glyph, char32_t ch, int x, int y, int advance,
                            std::string_view role, std::string_view font) {
        def::append_scene_glyph(def::scene_text_run(lines, role, font, {double(x), double(y)}, advance), glyph, ch);
    };
    if (kind == SceneKind::Screen && screen.kind == ScreenKind::TextPage)
        for (unsigned i = 0; i < screen.text_count; ++i) {
            const auto& cell = screen.text[i];
            append(cell.character, cell.character < 128 ? char32_t(cell.character) : U'\ufffd',
                   cell.x, cell.y, 8, "credits", "pre2/credits");
        }
    if (kind == SceneKind::Screen && screen.kind == ScreenKind::Scroll)
        scroll_captions(screen.scroll, [&](std::string_view text, int x, int y, int advance, std::string_view role) {
            for (const unsigned char ch : text) {
                append(ch == ' ' ? 0xff : caption_glyph(static_cast<char>(ch)),
                       ch < 128 ? char32_t(ch) : U'\ufffd', x, y, advance, role, "pre2/caption");
                x += advance;
            }
        });
    if (kind == SceneKind::Gameplay) {
        for (const auto& cell : game.hud.elements)
            if ((cell.art == HudArt::Glyph || cell.art == HudArt::Digit) && cell.index < 10)
                append(cell.index, char32_t('0' + cell.index), cell.x, cell.y + kHudTop, 16,
                       hud_roles[static_cast<std::size_t>(cell.field)],
                       cell.art == HudArt::Glyph ? "pre2/hud-glyph" : "pre2/hud-digit");
        for (const auto& cell : game.panel)
            if (cell.art == HudArt::Digit && cell.index < 10)
                append(cell.index, char32_t('0' + cell.index), cell.x, cell.y, 16, "tally", "pre2/hud-digit");
            else if (cell.art == HudArt::SpriteGlyph && cell.index <= 26)
                append(cell.index, cell.index == 26 ? U'%' : char32_t('A' + cell.index),
                       cell.x, cell.y, 16, "tally", "pre2/tally");
    }
    return lines;
}
}
