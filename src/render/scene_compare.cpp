#include "render/scene_compare.hpp"

#include <cstring>

namespace pre2::render {

namespace {

bool eq(const SceneSprite& a, const SceneSprite& b) {
    return a.slot == b.slot && a.id == b.id && a.gen == b.gen && a.frame == b.frame && a.mirror == b.mirror && a.pass == b.pass &&
           a.effect_phase() == b.effect_phase() &&
           a.screen_space == b.screen_space && a.margin_only == b.margin_only && a.object == b.object && a.world_x == b.world_x &&
           a.world_y == b.world_y && a.screen_x == b.screen_x && a.screen_y == b.screen_y;
}
bool eq(const SceneDot& a, const SceneDot& b) {
    return a.x == b.x && a.y == b.y && a.or_colour == b.or_colour && a.kind == b.kind && a.before_sprite == b.before_sprite &&
           a.margin_only == b.margin_only;
}
bool eq(const ForegroundTile& a, const ForegroundTile& b) { return a.column == b.column && a.row == b.row && a.tile == b.tile; }
bool eq(const PanelGlyph& a, const PanelGlyph& b) { return a.art == b.art && a.index == b.index && a.x == b.x && a.y == b.y; }
bool eq(const HudElement& a, const HudElement& b) {
    return a.art == b.art && a.index == b.index && a.field == b.field && a.x == b.x && a.y == b.y && a.x0 == b.x0 && a.y0 == b.y0 &&
           a.x1 == b.x1 && a.y1 == b.y1;
}
bool eq(const TilePaint& a, const TilePaint& b) {
    return a.valid == b.valid && a.tile == b.tile && a.tile_class == b.tile_class && a.backdrop_x == b.backdrop_x && a.backdrop_y == b.backdrop_y;
}
bool eq(const IrisPass& a, const IrisPass& b) { return a.radius == b.radius && a.stale_row == b.stale_row; }
bool eq(const ScreenTextCell& a, const ScreenTextCell& b) { return a.character == b.character && a.x == b.x && a.y == b.y; }

template <class List>
bool eq_list(const List& a, const List& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (!eq(a[i], b[i])) return false;
    return true;
}

bool eq_game(const GameplayScene& a, const GameplayScene& b) {
    if (a.surface != b.surface || a.camera_x != b.camera_x || a.camera_y != b.camera_y || a.fine_scroll != b.fine_scroll ||
        a.shake_rows != b.shake_rows || a.view_width != b.view_width || a.view_height != b.view_height || a.camera_cut != b.camera_cut ||
        a.level_flags != b.level_flags || a.room != b.room || a.camera_limit_column != b.camera_limit_column ||
        a.camera_limit_row != b.camera_limit_row || a.foreground_enabled != b.foreground_enabled || a.map != b.map ||
        a.anim_phase != b.anim_phase || a.modern != b.modern)
        return false;
    for (std::size_t i = 0; i < a.paints.size(); ++i)
        if (!eq(a.paints[i], b.paints[i])) return false;
    return eq_list(a.sprites, b.sprites) && eq_list(a.dots, b.dots) && eq_list(a.foreground, b.foreground) && eq_list(a.panel, b.panel) &&
           same_hud(a.hud, b.hud);
}

bool eq_ring(const RingView& a, const RingView& b) {
    if (a.start != b.start || a.pel != b.pel || a.visible_width != b.visible_width || a.screen != b.screen || a.scroll_x != b.scroll_x ||
        a.scroll_y != b.scroll_y || a.wave_phase != b.wave_phase || a.expert_flag != b.expert_flag || a.code_box != b.code_box ||
        a.code_state != b.code_state || a.marker_level != b.marker_level || a.marker_x != b.marker_x || a.marker_y != b.marker_y ||
        a.marker_frame != b.marker_frame || a.motif_x != b.motif_x || a.motif_y != b.motif_y)
        return false;
    if (a.pixels == b.pixels) return true;
    if (!a.pixels || !b.pixels) return false;
    return std::memcmp(a.pixels->data(), b.pixels->data(), a.pixels->size()) == 0;
}

bool eq_screen(const ScreenScene& a, const ScreenScene& b) {
    if (a.kind != b.kind || a.width != b.width || a.height != b.height || a.picture != b.picture || a.present_logo != b.present_logo ||
        a.text_count != b.text_count || a.font_segment_word != b.font_segment_word || a.fine_scroll != b.fine_scroll)
        return false;
    for (std::size_t i = 0; i < a.text_count && i < a.text.size(); ++i)
        if (!eq(a.text[i], b.text[i])) return false;
    return eq_ring(a.ring, b.ring);
}

bool compare(const Scene& a, const Scene& b, bool palette_and_progress) {
    if (a.kind != b.kind || a.sim_frame != b.sim_frame || a.sim_step != b.sim_step || a.level != b.level ||
        a.level_epoch != b.level_epoch || a.blank != b.blank)
        return false;
    if (palette_and_progress && a.palette != b.palette) return false;
    const Transition& s = a.transition;
    const Transition& t = b.transition;
    if (s.kind != t.kind || s.phase != t.phase || s.steps != t.steps || s.centre_x != t.centre_x || s.centre_y != t.centre_y ||
        s.radius != t.radius || s.iris_bottom_row != t.iris_bottom_row || !eq_list(s.iris_passes, t.iris_passes) ||
        !eq_list(s.iris_sprites, t.iris_sprites))
        return false;
    if (palette_and_progress && s.step != t.step) return false;
    return eq_game(a.game, b.game) && (a.kind != SceneKind::Screen || eq_screen(a.screen, b.screen));
}

}  // namespace

bool same_picture(const Scene& a, const Scene& b) { return compare(a, b, true); }
bool same_hud(const HudStrip& a, const HudStrip& b) { return eq_list(a.elements, b.elements); }
bool same_image(const Scene& a, const Scene& b) { return compare(a, b, false); }

}  // namespace pre2::render
