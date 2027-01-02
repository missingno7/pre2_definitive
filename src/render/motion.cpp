#include "render/motion.hpp"
#include <definitive/scene.hpp>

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

const SceneSprite* sprite_in_slot(const SceneSpriteList& list, u16 slot) {
    for (const SceneSprite& s : list)
        if (s.slot == slot && !s.screen_space) return &s;
    return nullptr;
}

def::Point2 world(const SceneSprite& sprite) {
    return {static_cast<double>(sprite.world_x), static_cast<double>(sprite.world_y)};
}

def::Point2 camera(const Scene& scene) {
    return {static_cast<double>(scene.game.camera_x), static_cast<double>(scene.game.camera_y)};
}

def::PoseSampler begin_pose(const Scene& a, const Scene& b, double alpha, Pose& out, bool predicted) {
    const double t = def::sample_alpha(alpha, kAlphaSteps);
    const bool keep_a = predicted || t == 0;
    const bool cut = b.game.camera_cut != CameraCut::None || a.level_epoch != b.level_epoch || a.level != b.level;
    const auto pose = def::sample_pose(camera(a), camera(b), t, 0, cut,
                                       keep_a ? def::SampleEndpoint::Previous : def::SampleEndpoint::Current);
    out.positions.clear();
    out.alpha = pose.alpha;
    out.interpolated = pose.active;
    out.view = keep_a ? &a : &b;
    out.x = pose.camera.x;
    out.y = pose.camera.y;
    return pose;
}

}  // namespace

void approach(const Scene& a, const Scene& b, double alpha, Scene& live, Pose& out) {
    const auto sampler = begin_pose(a, b, alpha, out, true);
    if (!sampler.active) return;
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
    if (hero && next &&
        (next->id != hero->id || next->margin_only != hero->margin_only ||
         !def::within_motion_distance(world(*hero), world(*next), kTeleportDistance)))
        next = nullptr;
    if (hero && next) {
        const def::Point2 player_pose = def::sample_position(world(*hero), world(*next), sampler.alpha);
        const double x = player_pose.x, y = player_pose.y;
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
        if (overlay && !overlay_shown && !overlay->margin_only) {
            sprites.push_back(SceneSprite{});
            // The overlay is drawn last of the regular sprites, over the body.
            for (std::size_t i = sprites.size() - 1; i > regular; --i) sprites[i] = sprites[i - 1];
            sprites[regular] = in_this_view(*overlay);
            for (SceneDot& d : live.game.dots)
                if (d.before_sprite >= regular) ++d.before_sprite;
        }
        out.positions.push_back(SpritePosition{next->id, x, y});
        if (overlay) {
            const auto overlay_pose = def::follow_anchor(world(*overlay), world(*next), player_pose);
            out.positions.push_back(SpritePosition{overlay->id, overlay_pose.x, overlay_pose.y});
        }
    }
    for (const SceneSprite& s : a.game.sprites) {
        if (s.screen_space || (hero && next && (s.slot == kPlayerSlot || s.slot == kOverlaySlot))) continue;
        const SceneSprite* to = same_sprite(s, b.game.sprites);
        if (!to || creature_became_record(s, *to)) continue;
        if (const auto position = sampler.motion(world(s), world(*to), kTeleportDistance))
            out.positions.push_back(SpritePosition{s.id, position->x, position->y});
    }
}

void interpolate(const Scene& a, const Scene& b, double alpha, Pose& out) {
    const auto sampler = begin_pose(a, b, alpha, out, false);
    if (!sampler.active) return;
    const SceneSprite* player = nullptr;
    for (const SceneSprite& s : b.game.sprites) {
        if (s.screen_space) continue;
        if (s.slot == kPlayerSlot && !player) player = &s;
        if (s.attached) continue;   // placed below, by the player's pose
        const SceneSprite* from = same_sprite(s, a.game.sprites);
        if (!from || creature_became_record(*from, s)) continue;
        if (const auto position = sampler.motion(world(*from), world(s), kTeleportDistance))
            out.positions.push_back(SpritePosition{s.id, position->x, position->y});
    }
    // The overlay's record position follows the player's animation pose; interpolated on its own
    // it would slide against the player. It keeps its place relative to the player of the view
    // shown.
    const SpritePosition* moved = player ? position_of(out.positions, player->id) : nullptr;
    if (!moved) return;
    const def::Point2 anchor = world(*player), presented{moved->x, moved->y};
    for (const SceneSprite& s : b.game.sprites)
        if (s.attached && !s.screen_space) {
            const auto position = def::follow_anchor(world(s), anchor, presented);
            out.positions.push_back(SpritePosition{s.id, position.x, position.y});
        }
}

}  // namespace pre2::render
