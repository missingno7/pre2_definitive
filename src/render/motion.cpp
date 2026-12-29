#include "render/motion.hpp"

#include <cmath>

namespace pre2::render {

namespace {

constexpr u16 kOverlaySlot = 0;
constexpr u16 kPlayerSlot = 1;
constexpr u16 kNoCel = 0xFFFF;   // a frame past every sprite sheet: nothing is drawn (cel_for)

const SpritePosition* position_of(const std::vector<SpritePosition>& positions, u32 id) {
    for (const SpritePosition& p : positions)
        if (p.id == id) return &p;
    return nullptr;
}

// The sprite of `list` that shows what `s` shows in a neighbouring view, by identity; null: none.
const SceneSprite* same_sprite(const SceneSprite& s, const SceneSpriteList& list) {
    for (const SceneSprite& o : list)
        if (o.id == s.id && o.gen == s.gen && !o.screen_space) return &o;
    // A widescreen margin handoff (docs/WIDESCREEN.md): the same authored record shown by a margin
    // record sprite and by a render slot, in either order (interpolate() excepts one case).
    if (!s.object) return nullptr;
    for (const SceneSprite& o : list)
        if (o.object == s.object && !o.screen_space) return &o;
    return nullptr;
}

// A creature that takes its spawner's record over (the record's margin sprite, then the creature's
// render slot) moves on from it; the record that comes back when the creature is gone is a new
// appearance at its own point.
bool creature_became_record(const SceneSprite& before, const SceneSprite& after) {
    return before.id != after.id && before.slot < kMarginSlotBase && world_object_kind(after.object) == WorldObjectKind::Spawner;
}

bool within_teleport(double x, double y) { return x * x + y * y <= kTeleportDistance * kTeleportDistance; }

double quantized(double alpha) { return std::round((alpha < 0 ? 0 : alpha > 1 ? 1 : alpha) * kAlphaSteps) / kAlphaSteps; }

const SceneSprite* sprite_in_slot(const SceneSpriteList& list, u16 slot) {
    for (const SceneSprite& s : list)
        if (s.slot == slot && !s.screen_space) return &s;
    return nullptr;
}

}  // namespace

void approach(const Scene& a, const Scene& b, double alpha, Scene& live, Pose& out) {
    alpha = quantized(alpha);
    out.positions.clear();
    out.alpha = alpha;
    out.interpolated = false;
    out.view = &a;
    out.x = a.game.camera_x;
    out.y = a.game.camera_y;
    if (alpha == 0 || b.game.camera_cut != CameraCut::None || a.level_epoch != b.level_epoch || a.level != b.level) return;
    out.interpolated = true;
    out.x += (b.game.camera_x - a.game.camera_x) * alpha;
    out.y += (b.game.camera_y - a.game.camera_y) * alpha;
    live = a;
    out.view = &live;
    SceneSpriteList& sprites = live.game.sprites;

    // The hero's next cels at his place in this view's camera and shake.
    const auto in_this_view = [&](SceneSprite s) {
        s.screen_x = static_cast<i16>(s.screen_x + b.game.camera_x - a.game.camera_x);
        s.screen_y = static_cast<i16>(s.screen_y + b.game.camera_y - a.game.camera_y - (b.game.shake_rows - a.game.shake_rows));
        return s;
    };
    const SceneSprite* hero = sprite_in_slot(a.game.sprites, kPlayerSlot);
    const SceneSprite* next = sprite_in_slot(b.game.sprites, kPlayerSlot);
    if (hero && next && (next->id != hero->id || next->margin_only != hero->margin_only || !within_teleport(next->world_x - hero->world_x, next->world_y - hero->world_y)))
        next = nullptr;
    if (hero && next) {
        const double x = hero->world_x + (next->world_x - hero->world_x) * alpha, y = hero->world_y + (next->world_y - hero->world_y) * alpha;
        const SceneSprite* overlay = sprite_in_slot(b.game.sprites, kOverlaySlot);
        std::size_t regular = 0;
        bool overlay_shown = false;
        for (std::size_t i = 0; i < sprites.size(); ++i) {
            SceneSprite& s = sprites[i];
            if (!s.margin_only) regular = i + 1;
            if (s.screen_space) continue;
            if (s.slot == kPlayerSlot) {
                s = in_this_view(*next);
            } else if (s.slot == kOverlaySlot) {
                if (overlay && overlay->margin_only == s.margin_only) s = in_this_view(*overlay);
                else s.frame = kNoCel;   // put away; its place in the list stays (the dots count sprites)
                overlay_shown = true;
            }
        }
        if (overlay && !overlay_shown && !overlay->margin_only && sprites.push_back(SceneSprite{})) {
            // The overlay is drawn last of the regular sprites, over the body.
            for (std::size_t i = sprites.size() - 1; i > regular; --i) sprites[i] = sprites[i - 1];
            sprites[regular] = in_this_view(*overlay);
            for (SceneDot& d : live.game.dots)
                if (d.before_sprite >= regular) ++d.before_sprite;
        }
        out.positions.push_back(SpritePosition{next->id, x, y});
        if (overlay) out.positions.push_back(SpritePosition{overlay->id, overlay->world_x + x - next->world_x, overlay->world_y + y - next->world_y});
    }
    for (const SceneSprite& s : a.game.sprites) {
        if (s.screen_space || (hero && next && (s.slot == kPlayerSlot || s.slot == kOverlaySlot))) continue;
        const SceneSprite* to = same_sprite(s, b.game.sprites);
        if (!to || creature_became_record(s, *to)) continue;
        const double move_x = to->world_x - s.world_x, move_y = to->world_y - s.world_y;
        if ((move_x != 0 || move_y != 0) && within_teleport(move_x, move_y))
            out.positions.push_back(SpritePosition{s.id, s.world_x + move_x * alpha, s.world_y + move_y * alpha});
    }
}

void interpolate(const Scene& a, const Scene& b, double alpha, Pose& out) {
    alpha = quantized(alpha);
    out.positions.clear();
    out.alpha = alpha;
    out.interpolated = false;
    out.view = alpha == 0 ? &a : &b;
    out.x = out.view->game.camera_x;
    out.y = out.view->game.camera_y;
    if (alpha == 0 || alpha == 1 || b.game.camera_cut != CameraCut::None || a.level_epoch != b.level_epoch || a.level != b.level) return;
    out.interpolated = true;
    out.x = a.game.camera_x + (b.game.camera_x - a.game.camera_x) * alpha;
    out.y = a.game.camera_y + (b.game.camera_y - a.game.camera_y) * alpha;
    const SceneSprite* player = nullptr;
    for (const SceneSprite& s : b.game.sprites) {
        if (s.screen_space) continue;
        if (s.slot == kPlayerSlot && !player) player = &s;
        if (s.attached) continue;   // placed below, by the player's pose
        const SceneSprite* from = same_sprite(s, a.game.sprites);
        if (!from || creature_became_record(*from, s)) continue;
        const double move_x = s.world_x - from->world_x, move_y = s.world_y - from->world_y;
        if ((move_x != 0 || move_y != 0) && within_teleport(move_x, move_y))
            out.positions.push_back(SpritePosition{s.id, from->world_x + move_x * alpha, from->world_y + move_y * alpha});
    }
    // The overlay's record position follows the player's animation pose; interpolated on its own
    // it would slide against the player. It keeps its place relative to the player of the view
    // shown.
    const SpritePosition* moved = player ? position_of(out.positions, player->id) : nullptr;
    if (!moved) return;
    const double px = moved->x - player->world_x, py = moved->y - player->world_y;
    for (const SceneSprite& s : b.game.sprites)
        if (s.attached && !s.screen_space) out.positions.push_back(SpritePosition{s.id, s.world_x + px, s.world_y + py});
}

}  // namespace pre2::render
