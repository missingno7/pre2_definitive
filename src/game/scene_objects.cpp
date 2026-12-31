#include "game/scene.hpp"
#include "game/captions.hpp"
#include "game/records.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {
namespace {
constexpr unsigned hud_slot = 0x20000;
constexpr unsigned panel_slot = 0x21000;
constexpr unsigned text_slot = 0x22000;
constexpr std::array hud_roles{"hud-lives", "hud-score", "hud-energy", "hud-bonus", "hud-strip"};

std::string_view sprite_role(const SceneSprite& sprite) {
    constexpr std::array gorilla{"gorilla-anchor", "gorilla-body", "gorilla-head",
        "gorilla-guard-arm", "gorilla-strike-arm"};
    if (sprite.gorilla_part < gorilla.size()) return gorilla[sprite.gorilla_part];
    if (sprite.burst_pickup) return "burst-pickup";
    if (sprite.slot >= kMarginSlotBase) {
        switch (world_object_kind(sprite.object)) {
        case WorldObjectKind::Pickup: return "pickup";
        case WorldObjectKind::Terrain: return "platform";
        case WorldObjectKind::Spawner: return "creature";
        default: return "margin";
        }
    }
    constexpr std::array roles{"player-overlay", "player", "projectile", "dust", "creature",
        "debris", "pickup", "points", "platform", "leaf", "boss-part", "boss-gauge"};
    return roles[static_cast<std::size_t>(role_of(sprite.slot).role)];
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
    const auto gorilla_owner = std::ranges::find_if(sprites, [](const auto& sprite) {
        return sprite.gorilla_part == 0;
    });
    for (const auto& sprite : sprites) {
        auto& object = add(sprite_id(sprite), sprite.frame, sprite_size(sprite.frame),
            {sprite.screen_x + camera.x, sprite.screen_y + camera.y}, sprite_role(sprite));
        object.effect = sprite.pass;
        object.effect_phase = sprite.effect_phase();
        object.authored = sprite.gorilla_part == 0xff ? sprite.object :
            (std::uint64_t{1} << 32) | sprite.gorilla_part;
        object.mirrored = sprite.mirror;
        if (sprite.attached && player != sprites.end()) {
            object.owner = object.parent = sprite_id(*player);
            object.position = {double(sprite.screen_x - player->screen_x), double(sprite.screen_y - player->screen_y)};
        }
        if (sprite.gorilla_part != 0xff && gorilla_owner != sprites.end() && &sprite != &*gorilla_owner)
            object.owner = sprite_id(*gorilla_owner);
    }
    const auto hud_asset = [](HudArt art, u8 index) {
        return (std::uint64_t{1} << 32) | (std::uint64_t{static_cast<u8>(art)} << 8) | index;
    };
    for (unsigned i = 0; (gameplay || sprite_screen) && i < game.hud.elements.size(); ++i) {
        const auto& item = game.hud.elements[i];
        add({hud_slot + i, 0}, hud_asset(item.art, item.index),
            {double(HudStrip::art_width(item.art)), double(HudStrip::art_height(item.art))},
            {camera.x + item.x, camera.y + kHudTop + item.y}, hud_roles[static_cast<std::size_t>(item.field)]);
    }
    for (unsigned i = 0; gameplay && i < game.panel.size(); ++i) {
        const auto& item = game.panel[i];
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
    const auto append = [&](char ch, int x, int y, int advance, std::string_view role) {
        if (lines.empty() || lines.back().role != role || lines.back().advance != advance ||
            lines.back().origin.y != y || lines.back().origin.x + advance * lines.back().text.size() != x)
            lines.push_back({{}, role, {double(x), double(y)}, advance, {}});
        lines.back().text.push_back(ch);
    };
    if (kind == SceneKind::Screen && screen.kind == ScreenKind::TextPage)
        for (unsigned i = 0; i < screen.text_count; ++i) {
            const auto& cell = screen.text[i];
            append(static_cast<char>(cell.character), cell.x, cell.y, 8, "credits");
        }
    if (kind == SceneKind::Screen && screen.kind == ScreenKind::Scroll)
        scroll_captions(screen.scroll, [&](std::string_view text, int x, int y, int advance, std::string_view role) {
            lines.push_back({std::string(text), role, {double(x), double(y)}, advance, {}});
        });
    if (kind == SceneKind::Gameplay) {
        for (const auto& cell : game.hud.elements)
            if ((cell.art == HudArt::Glyph || cell.art == HudArt::Digit) && cell.index < 10)
                append(char('0' + cell.index), cell.x, cell.y + kHudTop, 16,
                       hud_roles[static_cast<std::size_t>(cell.field)]);
        for (const auto& cell : game.panel)
            if (cell.art == HudArt::Digit && cell.index < 10)
                append(char('0' + cell.index), cell.x, cell.y, 16, "tally");
            else if (cell.art == HudArt::SpriteGlyph && cell.index <= 26)
                append(cell.index == 26 ? '%' : char('A' + cell.index), cell.x, cell.y, 16, "tally");
    }
    return lines;
}
}
