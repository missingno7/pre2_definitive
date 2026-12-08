// The simulation's view geometry and the optional TRUE WIDESCREEN SIMULATION
// (docs/WIDESCREEN_SIMULATION.md): a deliberate, optional departure from the original game in
// which the simulation's own viewport is wider than 320 pixels. Port of pre2_recon c/view.c,
// c/view.h and native/level_regions.c (pre2_region_policy), commit
// 314aa21537ec5cef08722405405d7ef663025fdd.
//
// The classic simulation is the default: ViewGeometry{} is the original 20 x 11 tile window and
// every rule that reads it is then the original rule, constant for constant. The variant is a
// run input: Game::request_wide_simulation sets ViewState::requested_width; LevelStart latches it
// (begin_level_view) unless a demo plays; the exit, tally and game-over stages select the 320
// geometry again (view_stage). The width never changes inside a level.
#pragma once

#include <array>

#include "core/int.hpp"

namespace pre2 {

struct Sim;
struct GameState;

inline constexpr u16 kClassicViewWidth = 320;
inline constexpr u16 kWideViewMaxWidth = 640;
inline constexpr u16 kWideViewStep = 16;

// The tile window and the camera thresholds of one view width (c/view.c `aperture`). The
// defaults are the original's (camera.md 3.1, 3.4; player.c idle look; EnterLevelView).
struct ViewGeometry {
    u16 width_px = kClassicViewWidth;
    u16 height_px = 176;
    u16 cols = 20;               // tile columns of the view
    u16 rows = 11;               // tile rows of the view
    u16 summary_rows = 12;       // rows of the 20x12 ring the tile summaries cover
    // UpdateHorizontalCamera: measured on the original 20-column window centred in the view.
    u16 follow_center = 10;
    u16 follow_start_left = 4;
    u16 follow_start_right = 16;
    u16 follow_stop_left = 5;
    u16 follow_stop_right = 15;
    // UpdatePlayerStateIdle's look-around pan (loc_5D83).
    u16 idle_look_left = 2;
    u16 idle_look_right = 17;
    // EnterLevelView's entry pan: threshold column and the number of columns.
    u16 entry_pan_threshold = 12;
    u16 entry_pan_tiles = 10;
};

// c/view.c aperture(width).
ViewGeometry view_geometry(u16 width);

// The simulation's region kinds (native/level_regions.h Pre2RegionKind).
enum class RegionKind : u8 {
    Main,         // the level's main region
    TowerLower,   // level 5: the lower encounter band entered through its cave record
    CaveLocked,   // a cave arrival with a nonzero follow gate: a stationary authored 320 screen
    CaveFree,     // a free-follow cave arrival (its outer walls are not mapped)
};

// pre2_region_policy's result: the view's effective width, the columns the simulation may
// activate (first..end, and below world_right), the camera interval and the world's right edge.
struct RegionPolicy {
    u16 effective_width_px = kClassicViewWidth;
    u16 first_column = 0;
    u16 end_column = 256;
    u16 world_right_column = 256;
    u16 camera_min_col = 0;
    u16 camera_max_col = 0;
    bool fixed_aperture = false;
};

// pre2_region_policy (native/level_regions.c) for `level` with the level header's
// CameraRightLimitCol `header_right_camera`, region `kind`, the latched width and the camera
// column the region is measured at.
RegionPolicy region_policy(unsigned level, u16 header_right_camera, RegionKind kind, u16 requested_width, u16 camera_col);

// The pool roles that grow in the variant (c/pools.h Pre2PoolKind).
enum class PoolKind : u8 { Child, Particle, DrawList, Popup, Point, Terrain };
inline constexpr unsigned kPoolKindCount = 6;

// Everything the view and its variant keep (S: the request; L: the rest, latched at LevelStart
// and kept until the exit / game-over stage or the next LevelStart). Not original state.
struct ViewState {
    u16 requested_width = kClassicViewWidth;   // S: the run input (Game::request_wide_simulation)
    u16 latched_width = kClassicViewWidth;     // the request as LevelStart latched it
    bool variant = false;                      // pre2_view.variant: latched_width > 320 and no demo
    RegionKind region = RegionKind::Main;
    u16 region_anchor_col = 0;                 // the arrival camera column of a cave region
    ViewGeometry geo{};                        // the effective geometry (the region's width)
    u16 camera_min_col = 0;
    u16 camera_max_col = 0;
    u16 logical_right_px = 0;                  // the world's right edge for the player's X
    // c/pools.c: the current capacity of each growable role (0 = not grown yet) and the
    // occupancy high-water marks (index + 1 of the highest record handed out) of this level.
    std::array<u16, kPoolKindCount> pool_count{};
    std::array<u16, kPoolKindCount> pool_highwater{};
};

// Requested widths: 320 (classic) or 336..640 in multiples of 16 (pre2_view_configure).
bool valid_wide_width(u16 width);

// pre2_view_begin_level (LevelStart, before LoadLevel's effects are read): latch the request,
// select the variant unless a demo plays, region Main, then pre2_view_refresh.
void begin_level_view(Sim& g);

// pre2_view_refresh (MainFrameStep head, EnterLevelView after CameraCol/Row 0): the region's
// effective geometry and camera interval at the current camera.
void refresh_view(Sim& g);

// pre2_view_stage (LevelTransitionStart, GameOverPath): the authored 320 stage. In the variant
// every render record from slot 2 on is freed and the camera is reframed around the player
// (and the composing image with it) before the iris and the exit walk read camera-relative
// coordinates; then the classic geometry.
void view_stage(Sim& g);

// pre2_view_cave (TryCaveTrigger): the arrival region of a cave record and its camera column
// clamped into that region's camera interval. Classic: `target_col` unchanged.
u16 view_cave(Sim& g, u8 gate, u16 target_col);

// pre2_view_candidate: the world point may be activated (it lies in the region's columns and
// left of its world edge). Always true in the classic simulation.
bool view_candidate(const Sim& g, u16 x, u16 y);


// The terrain projection's test in the variant: the region's columns and the 20h pixels beyond
// them on each side that the original's own projection window covers.
bool view_terrain_candidate(const Sim& g, u16 x);

// RestartFromCheckpoint, before its EnterLevelView: the view's region is the one the checkpoint
// lies in (the main region; in the tower level, the lower encounter by its columns). Classic:
// nothing.
void view_checkpoint(Sim& g);

}  // namespace pre2
