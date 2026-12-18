// The view geometry, the region policy and the latch points of the widescreen simulation
// (view.hpp). pre2_recon c/view.c and native/level_regions.c pre2_region_policy.
#include "game/view.hpp"

#include <algorithm>

#include "game/pools.hpp"
#include "game/present.hpp"
#include "game/present_internal.hpp"
#include "game/sim.hpp"

namespace pre2 {

namespace {

constexpr unsigned kLevelTower = 5;          // LEVEL6: the tower and its lower encounter
constexpr u16 kTowerLowerCamera = 35;        // the camera column the tower's cave trigger pans to
constexpr u16 kTowerLowerCameraMax = 46;     // LEVEL6 CameraRightLimitCol
constexpr u16 kTowerLowerWorldRight = 66;    // 46 + 20
constexpr u16 kCaveColumnCap = 236;          // ScrollViewRight's limit while a cave trigger pans

// The level-lifetime facts the policy needs besides the header (level_regions.c `levels`):
// the backing columns that are world (levels 9 and 14 end at column 20) and the authored
// fixed apertures (the tower level, level 9, level 14).
struct LevelFacts {
    u16 end_column;
    bool fixed_aperture;
};
constexpr std::array<LevelFacts, 16> kLevelFacts = {{
    {256, false}, {256, false}, {256, false}, {256, false}, {256, false}, {256, true}, {256, false}, {256, false},
    {256, false}, {20, true},   {256, false}, {256, false}, {256, false}, {256, false}, {20, true},  {256, false},
}};

u16 header_right_camera(const Sim& g) {
    // The shipped header value: the live word is 236 while a cave trigger pans.
    return g.level_assets(g.st.game.current_level).file.header.camera_right_limit_col;
}

RegionPolicy current_policy(const Sim& g) {
    const ViewState& v = g.st.view;
    const u16 col = v.region == RegionKind::Main ? g.st.camera.camera_col : v.region_anchor_col;
    return region_policy(g.st.game.current_level, header_right_camera(g), v.region, v.latched_width, col);
}

void apply_policy(ViewState& v, const RegionPolicy& p) {
    v.geo = view_geometry(p.effective_width_px);
    v.camera_min_col = p.camera_min_col;
    v.camera_max_col = p.camera_max_col;
    // The world's right edge stays authored even when the camera maximum moves left.
    v.logical_right_px = static_cast<u16>(p.world_right_column * 16u);
}

}  // namespace

bool valid_wide_width(u16 width) {
    return width >= kClassicViewWidth && width <= kWideViewMaxWidth && width % kWideViewStep == 0;
}

// c/view.c aperture: the camera follows as the original does, measured on the original
// 20-column window centred in the wider view: it starts when the player is four columns from
// that window's edge and pans the original eleven columns, so the extra width is margin on both
// sides. The entry pan uses the view's own half width.
ViewGeometry view_geometry(u16 width) {
    ViewGeometry g;
    g.width_px = width;
    g.cols = static_cast<u16>(width / 16u);
    const u16 inset = static_cast<u16>((g.cols - 20u) / 2u);
    g.follow_center = static_cast<u16>(inset + 10u);
    g.follow_start_left = static_cast<u16>(inset + 4u);
    g.follow_start_right = static_cast<u16>(inset + 16u);
    g.follow_stop_left = static_cast<u16>(inset + 5u);
    g.follow_stop_right = static_cast<u16>(inset + 15u);
    g.idle_look_left = static_cast<u16>(inset + 2u);
    g.idle_look_right = static_cast<u16>(inset + 17u);
    g.entry_pan_threshold = static_cast<u16>(g.cols / 2u + 2u);
    g.entry_pan_tiles = static_cast<u16>(g.cols / 2u);
    return g;
}

// pre2_region_policy (native/level_regions.c).
//
// Deviation from the reconstruction's table (named rule): the authored right camera of the
// main region is the level header's CameraRightLimitCol, as in the presentation contract
// pre2_region_for_view (render/regions.cpp). The reconstruction's simulation table carries
// 124/140/140 for levels 1/3/12; native-widescreen.md states these are not the shipped header
// values (108/236/236). 124 would let the wider view and the player reach columns the
// presentation region blacks out (level 1 ends at column 128); 140 would stop the player at
// column 160 of levels 3 and 12, whose worlds (and exits) reach column 256.
RegionPolicy region_policy(unsigned level, u16 header_right_camera, RegionKind kind, u16 requested_width, u16 camera_col) {
    if (level >= kLevelFacts.size()) level = 0;
    if (!valid_wide_width(requested_width)) requested_width = kClassicViewWidth;
    const LevelFacts& facts = kLevelFacts[level];
    // pre2_region_backing_policy.
    RegionPolicy p;
    p.effective_width_px = requested_width;
    p.first_column = 0;
    p.end_column = facts.end_column;
    p.world_right_column = static_cast<u16>(header_right_camera + 20u);
    p.camera_min_col = 0;
    p.camera_max_col = header_right_camera;
    p.fixed_aperture = facts.fixed_aperture;

    // The tower's columns 0..19 are the climbing room. The lower encounter starts at camera
    // column 35 and keeps its authored moving 320 aperture.
    if (level == kLevelTower && kind == RegionKind::Main) {
        const bool tower = camera_col < kTowerLowerCamera;
        p.effective_width_px = kClassicViewWidth;
        p.fixed_aperture = true;
        p.first_column = 0;
        p.end_column = tower ? 20 : 256;
        p.camera_min_col = tower ? 0 : kTowerLowerCamera;
        p.camera_max_col = tower ? 0 : kTowerLowerCameraMax;
        p.world_right_column = tower ? 20 : kTowerLowerWorldRight;
        return p;
    }
    if (level == kLevelTower && kind == RegionKind::TowerLower) {
        p.effective_width_px = kClassicViewWidth;
        p.fixed_aperture = true;
        p.first_column = kTowerLowerCamera;
        p.end_column = kTowerLowerWorldRight;
        p.camera_min_col = kTowerLowerCamera;
        p.camera_max_col = kTowerLowerCameraMax;
        p.world_right_column = kTowerLowerWorldRight;
        return p;
    }
    // A single authored 20-column band wins over a cave descriptor too: no arrival can expose
    // level 9's graphics bank (LEVELA: columns 20..49 hold the panel graphics) or move level 14
    // (LEVELF: one 20-column vertical band) sideways out of its band.
    if (p.fixed_aperture && p.end_column - p.first_column == 20) {
        p.effective_width_px = kClassicViewWidth;
        return p;
    }
    if (kind == RegionKind::CaveFree) {
        // A free-follow arrival scrolls like the main region and keeps the requested width: only
        // a locked screen is a room. Its outer walls are not mapped (native-widescreen.md: 36
        // unproven extents), so the wide view can show what lies beside it in the map, as the
        // original's own idle look does at 320. The record proves its 20-column arrival
        // aperture even beyond the header's conditional limit (a canonical column-236 arrival
        // is not clamped back to the main world's edge).
        const u16 cols = static_cast<u16>(p.effective_width_px / 16u);
        const u16 col = camera_col > kCaveColumnCap ? kCaveColumnCap : camera_col;
        if (p.world_right_column < col + 20u) p.world_right_column = static_cast<u16>(col + 20u);
        p.camera_max_col = p.world_right_column > cols ? static_cast<u16>(p.world_right_column - cols) : 0;
        return p;
    }
    if (kind == RegionKind::CaveLocked) {
        // A nonzero follow gate: a stationary authored 320x176 screen (8 records, proven).
        const u16 left = camera_col > kCaveColumnCap ? kCaveColumnCap : camera_col;
        p.effective_width_px = kClassicViewWidth;
        p.fixed_aperture = true;
        p.first_column = left;
        p.end_column = static_cast<u16>(left + 20u);
        p.world_right_column = static_cast<u16>(left + 20u);
        p.camera_min_col = left;
        p.camera_max_col = left;
        return p;
    }
    if (p.fixed_aperture) p.effective_width_px = kClassicViewWidth;
    // The authored world-right edge stays where it is when the aperture grows.
    const u16 cols = static_cast<u16>(p.effective_width_px / 16u);
    const u16 shrink = cols > 20 ? static_cast<u16>(cols - 20u) : 0;
    p.camera_max_col = header_right_camera > shrink ? static_cast<u16>(header_right_camera - shrink) : 0;
    return p;
}

u16 camera_px_x(const GameState& s) { return static_cast<u16>(s.camera.camera_col * 16 + s.view.modern.fine_x); }

u16 camera_px_y(const GameState& s) { return static_cast<u16>(s.camera.camera_row * 16 + s.per_life.fine_scroll); }

void latch_modern_camera(Sim& g, bool note_cut) {
    ModernCamera& m = g.st.view.modern;
    const bool want = m.requested && g.st.input_log.demo_playback == 0;
    if (want == m.active) return;
    m.active = want;
    m.fine_x = 0;
    m.look = 0;
    m.state = follow::FollowState{};
    m.view = ModernCameraView{};
    if (note_cut) note_camera_cut(g, CameraCut::Room);
}

// Own rule (modern camera, classic simulation). The tower level's lower encounter (columns
// 35..65, entered through its cave record) is walled in, so the original camera, which only moves
// when the player nears an edge of its window, never shows the tower beside it; a camera that
// keeps the player near the middle would. While the player is in the encounter's columns its
// first column is the camera's minimum (the widescreen simulation's TowerLower region).
u16 camera_left_limit_col(const Sim& g) {
    const GameState& s = g.st;
    if (s.view.variant) return s.view.camera_min_col;
    if (!s.view.modern.active) return 0;
    if (s.game.current_level == kLevelTower && (s.live.header.level_flags & 2) == 0 && as_unsigned(s.slots.player.x) / 16u >= kTowerLowerCamera)
        return kTowerLowerCamera;
    return 0;
}

// pre2_view_begin_level.
void begin_level_view(Sim& g) {
    ViewState& v = g.st.view;
    v.latched_width = valid_wide_width(v.requested_width) ? v.requested_width : kClassicViewWidth;
    v.variant = v.latched_width > kClassicViewWidth && g.st.input_log.demo_playback == 0;
    v.region = RegionKind::Main;
    v.region_anchor_col = 0;
    v.geo = view_geometry(kClassicViewWidth);
    // The modern camera: latched here too (a LoadLevel cut follows, so no cut of its own); a new
    // level seeds the controller at its first step.
    latch_modern_camera(g, false);
    v.modern.fine_x = 0;
    v.modern.look = 0;
    v.modern.state = follow::FollowState{};
    refresh_view(g);
}

// pre2_view_refresh.
void refresh_view(Sim& g) {
    if (!g.st.view.variant) return;
    apply_policy(g.st.view, current_policy(g));
}

// pre2_view_stage.
void view_stage(Sim& g) {
    GameState& s = g.st;
    ViewState& v = s.view;
    // Own rule: the modern camera ends at the stage. Its fine X goes (the camera back on its
    // tile, as the original's exit walk and iris read it) and the composing image moves with it.
    const int fine = v.modern.fine_x;
    if (v.modern.active) {
        v.modern.fine_x = 0;
        v.modern.look = 0;
        v.modern.state = follow::FollowState{};
        v.modern.view = ModernCameraView{};
    }
    if (!v.variant && fine != 0) present_detail::reframe_composing_image(g, -fine);
    if (v.variant) {
        for (unsigned n = 2; n < render_count(s); ++n) {
            const unsigned slot = render_slot(s, n);
            SlotHeader& h = s.slots.header(slot);
            if (h.frame == kSlotFree) continue;
            h.frame = kSlotFree;
            bump_slot_generation(g, slot);
        }
        // Reframe the authored 320 stage around the player before its iris and exit walk
        // consume camera-relative coordinates. The composing image (the picture the iris
        // freezes) moves with the camera and becomes the 320 window.
        const u16 player_x = as_unsigned(s.slots.player.x);   // this own rule reads the word unsigned
        const u16 camera_x = static_cast<u16>(s.camera.camera_col * 16);
        u16 delta = 0;
        if (player_x > static_cast<u16>(camera_x + 312u)) {
            u16 col = static_cast<u16>((player_x - 160u) / 16u);
            // Own rule (not in recon): the 320 stage stays inside the region's world, so a player
            // at the world's right edge does not put columns past it into the frozen picture.
            // The region's last 320 camera column is world_right - 20; player_x < world_right * 16
            // keeps the player inside the stage (player_x - col * 16 < 320).
            const unsigned last = v.logical_right_px / 16u >= 20u ? v.logical_right_px / 16u - 20u : 0u;
            if (col > last) col = static_cast<u16>(std::max<unsigned>(last, s.camera.camera_col));
            delta = static_cast<u16>(col - s.camera.camera_col);
            s.camera.camera_col = col;
        }
        present_detail::reframe_composing_image(g, static_cast<int>(delta) * 16 - fine);
    }
    v.variant = false;
    v.geo = view_geometry(kClassicViewWidth);
}

// pre2_view_cave: select the arrival region before the equality pan rather than changing its
// destination underneath ScrollViewRight's bound.
u16 view_cave(Sim& g, u8 gate, u16 target_col) {
    ViewState& v = g.st.view;
    if (!v.variant) return target_col;
    v.region = g.st.game.current_level == kLevelTower ? RegionKind::TowerLower : gate != 0 ? RegionKind::CaveLocked : RegionKind::CaveFree;
    v.region_anchor_col = target_col;
    const RegionPolicy p = region_policy(g.st.game.current_level, header_right_camera(g), v.region, v.latched_width, target_col);
    apply_policy(v, p);
    if (target_col < p.camera_min_col) target_col = p.camera_min_col;
    if (target_col > p.camera_max_col) target_col = p.camera_max_col;
    return target_col;
}

// pre2_view_candidate.
bool view_candidate(const Sim& g, i16 x, i16 y) {
    (void)y;
    if (!g.st.view.variant) return true;
    const RegionPolicy p = current_policy(g);
    const unsigned col = as_unsigned(x) / 16u;   // the word read unsigned: a point left of the map is far right
    return col >= p.first_column && col < p.end_column && col < p.world_right_column;
}

// Own rule (not in recon, whose projection keeps strictly to the region's columns). The original
// projects a platform while it is less than 32 pixels outside the view on either side
// (UpdateTerrainEntities: -32 < x - camera < 352), and a platform carries its rider for those
// 32 pixels: that is what takes the player past the edge of a locked screen, where the
// out-of-view rule kills him. With the region's columns alone the platform stopped existing at
// the edge itself and the rider dropped off it inside the screen.
bool view_terrain_candidate(const Sim& g, i16 x) {
    if (!g.st.view.variant) return true;
    const RegionPolicy p = current_policy(g);
    const int left = p.first_column * 16;
    const int right = std::min(p.end_column, p.world_right_column) * 16;
    constexpr int kMargin = 32;
    const int word = as_unsigned(x);   // read unsigned: a platform left of the map is far right
    return word > left - kMargin && word < right + kMargin;
}

// Own rule (not in recon, which keeps the cave's region). RestartFromCheckpoint runs
// ResetLevelState, which clears the per-life ScrollFollowGate: the original's camera is free
// again and EnterLevelView pans it from column 0 to the checkpoint. The region of a cave arrival
// ends there too; kept, its camera interval (the locked screen's one column) holds the camera
// away from the checkpoint, the player is out of view on the first frame, and every restart
// costs a life until none is left. The tower level's lower encounter is a region by its columns.
void view_checkpoint(Sim& g) {
    ViewState& v = g.st.view;
    if (!v.variant) return;
    const unsigned col = as_unsigned(g.st.level.checkpoint_x) / 16u;   // this own rule reads the word unsigned
    const bool lower = g.st.game.current_level == kLevelTower && col >= kTowerLowerCamera && col < kTowerLowerWorldRight;
    v.region = lower ? RegionKind::TowerLower : RegionKind::Main;
    v.region_anchor_col = lower ? kTowerLowerCamera : u16{0};
}

}  // namespace pre2
