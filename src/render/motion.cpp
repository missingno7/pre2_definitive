#include "render/motion.hpp"

#include <cmath>

#include "render/regions.hpp"

namespace pre2::render {

void interpolate(const Scene& a, const Scene& b, double alpha, Pose& out) {
    alpha = alpha < 0 ? 0 : alpha > 1 ? 1 : alpha;
    out.positions.clear();
    out.alpha = alpha;
    out.view = alpha == 0 ? &a : &b;
    out.x = out.view->game.camera_x;
    out.y = out.view->game.camera_y;
    if (alpha == 0 || alpha == 1 || b.game.camera_cut != CameraCut::None || a.level_epoch != b.level_epoch || a.level != b.level) return;
    out.x = a.game.camera_x + (b.game.camera_x - a.game.camera_x) * alpha;
    out.y = a.game.camera_y + (b.game.camera_y - a.game.camera_y) * alpha;
    for (const SceneSprite& s : b.game.sprites) {
        if (s.screen_space) continue;
        const SceneSprite* from = nullptr;
        for (const SceneSprite& old : a.game.sprites) {
            if (old.id != s.id || old.gen != s.gen || old.screen_space) continue;
            from = &old;
            break;
        }
        // A widescreen margin handoff (docs/WIDESCREEN.md): the same authored record shown by a
        // margin record sprite and by a render slot, in either order, except a child replaced by
        // its entity's record (the child is gone; the record is a new appearance at its point).
        if (!from && s.object) {
            for (const SceneSprite& old : a.game.sprites) {
                if (old.object != s.object || old.screen_space) continue;
                const bool record_to_any = old.slot >= kMarginSlotBase;
                if (record_to_any || world_object_kind(s.object) != WorldObjectKind::Entity) from = &old;
                break;
            }
        }
        if (!from) continue;
        const double dx = s.world_x - from->world_x, dy = s.world_y - from->world_y;
        if ((dx != 0 || dy != 0) && dx * dx + dy * dy <= kTeleportDistance * kTeleportDistance)
            out.positions.push_back(SpritePosition{s.id, from->world_x + dx * alpha, from->world_y + dy * alpha});
    }
}

void follow_camera(CameraFollow& s, const Pose& p, LogicalTime t, int w, double tau, double& x, double& y) {
    const Scene& scene = *p.view;
    const GameplayScene& v = scene.game;
    const SceneSprite* player = nullptr;
    for (const SceneSprite& sp : v.sprites)
        if (sp.slot == 1 && !sp.screen_space) {
            player = &sp;
            break;
        }
    const AuthoredRegion region = region_for_view(scene);
    const double sw = v.view_width > 320 ? v.view_width : 320;
    const double tx = p.x - (w - sw) / 2.0, ty = p.y;
    // The seed tag keeps region + 1 apart from the player identity, so either change reseeds.
    const int region_seed = static_cast<int>(region.id) + 1;
    const u32 id = player ? player->id : 0;
    const bool cut = v.camera_cut != CameraCut::None;
    const bool seed = s.seeded != region_seed || t < s.time || s.epoch != scene.level_epoch || s.player_id != id ||
                      (cut && s.cut_frame != scene.sim_frame);
    if (seed) {
        s.x = tx;
        s.y = ty;
    } else if (player && !region.fixed_screen) {
        double px = player->world_x, py = player->world_y;
        for (const SpritePosition& q : p.positions)
            if (q.id == player->id) {
                px = q.x;
                py = q.y;
                break;
            }
        const double k = tau > 0 ? -std::expm1(-(t - s.time).seconds() / tau) : 1.0;
        s.x += (px - w / 2.0 - s.x) * k;
        s.y += (py - 88.0 - s.y) * k;
    } else {
        s.x = tx;
        s.y = ty;
    }
    if (v.level_flags & 4) s.y = p.y;
    const PresentWindow window = present_window(scene, s.x, s.y, w, kViewHeight);
    s.x = window.x;
    s.y = window.y;
    s.time = t;
    s.epoch = scene.level_epoch;
    s.player_id = id;
    s.seeded = region_seed;
    if (cut) s.cut_frame = scene.sim_frame;
    x = s.x;
    y = s.y;
}

}  // namespace pre2::render
