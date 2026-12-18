#include "render/motion.hpp"

#include <cmath>

namespace pre2::render {

namespace {

constexpr u16 kPlayerSlot = 1;

const SpritePosition* position_of(const std::vector<SpritePosition>& positions, u32 id) {
    for (const SpritePosition& p : positions)
        if (p.id == id) return &p;
    return nullptr;
}

}  // namespace

void interpolate(const Scene& a, const Scene& b, double alpha, Pose& out) {
    alpha = alpha < 0 ? 0 : alpha > 1 ? 1 : alpha;
    alpha = std::round(alpha * kAlphaSteps) / kAlphaSteps;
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
        const SceneSprite* from = nullptr;
        for (const SceneSprite& old : a.game.sprites) {
            if (old.id != s.id || old.gen != s.gen || old.screen_space) continue;
            from = &old;
            break;
        }
        // A widescreen margin handoff (docs/WIDESCREEN.md): the same authored record shown by a
        // margin record sprite and by a render slot, in either order, except a creature replaced by
        // its spawner's record (the creature is gone; the record is a new appearance at its point).
        if (!from && s.object) {
            for (const SceneSprite& old : a.game.sprites) {
                if (old.object != s.object || old.screen_space) continue;
                const bool record_to_any = old.slot >= kMarginSlotBase;
                if (record_to_any || world_object_kind(s.object) != WorldObjectKind::Spawner) from = &old;
                break;
            }
        }
        if (!from) continue;
        const double move_x = s.world_x - from->world_x, move_y = s.world_y - from->world_y;
        if ((move_x != 0 || move_y != 0) && move_x * move_x + move_y * move_y <= kTeleportDistance * kTeleportDistance)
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
