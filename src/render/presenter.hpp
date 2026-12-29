// The enhanced presenter: published Scenes with the logical time each became the picture on
// screen -> the picture for any logical time (docs/REUSE.md sections 1.3-1.9). Port of the
// consume side of pre2_recon native/presenter.c (presenter_push, presenter_render), commit
// 314aa21537ec5cef08722405405d7ef663025fdd, on the native Scene. The picture's camera is always
// the simulation's published camera (with the modern camera, the simulation's dead-zone camera of
// game/follow_camera.hpp), interpolated between two views; there is no camera of the presenter's
// own.
//
// Pure presentation: it never touches the game, reads no clock and holds no globals. Its only
// input history is the bounded history of distinct published pictures.
//
// Time conventions (native-presenter.md "Ownership and clocks"):
//  - A pushed scene equal to the previous one (scene_compare.hpp same_picture) is a repeat: it
//    keeps the time of its first push.
//  - Interpolation, smooth transitions and smooth fades delay the whole presentation by one gameplay frame
//    (kPresentationDelay), so both endpoints of every interval have been published; nothing is
//    extrapolated and no unpublished destination is shown.
//  - With run_ahead there is no delay: the game says what it will publish next (set_ahead,
//    Game::look_ahead), and that picture is the later endpoint of the interval `now` lies in. It
//    is the game's own next picture, not an extrapolation; a key pressed before its time changes
//    it, and the caller sets the new one. In play the picture keeps the published content and
//    moves toward the next (motion.hpp approach).
//  - With every enhancement off and width 320 the picture is exactly
//    to_xrgb(render_faithful(newest scene pushed at or before `now`)).
//  - The picture for a time is a function of the pushed history, the picture set ahead and the settings only, not of
//    how often or at which times render() was called before.
#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <span>
#include <vector>

#include "assets/level.hpp"
#include "assets/store.hpp"
#include "core/logical_time.hpp"
#include "game/scene.hpp"
#include "render/assets.hpp"
#include "render/faithful.hpp"
#include "render/frame.hpp"
#include "render/motion.hpp"
#include "render/regions.hpp"

namespace pre2::render {

// One gameplay frame: three timer ticks (presenter.h PRESENTER_DELAY_NS).
inline constexpr LogicalDuration kPresentationDelay = kTimerTick + kTimerTick + kTimerTick;
inline constexpr int kMaxPresentWidth = 2048;
inline constexpr std::size_t kPresenterHistory = 32;   // distinct pictures kept

struct PresenterSettings {
    bool interpolation = false;       // sprite and camera interpolation between published views
    bool smooth_transitions = false;  // iris, column reveal, staggered wipe, map scroll
    bool smooth_fades = false;        // palette fades blended between the published palette states
    bool run_ahead = false;           // the three above without their delay (needs set_ahead)
    int width = kScreenWidth;         // gameplay output width, even, 320..2048 (presentation only)
    BackdropPolicy backdrop = BackdropPolicy::Black;
    HudLayout hud = HudLayout::Anchored;
    unsigned tile_levels = 0;     // one bit per level with replacement tiles
};

// 0xFFRRGGBB pixels, row-major. pixel_aspect = width / height of one pixel as the original
// showed it (5:6 for the 200-row pictures, 1 for the 640x480 intro picture); a wider gameplay
// output keeps the pixel shape.
struct RgbFrame {
    int width = 0;
    int height = 0;
    std::vector<u32> xrgb;
    double pixel_aspect = 1.0;
};

// The immutable assets the presenter draws from; all must outlive it. `levels` is indexed by
// Scene::level (all 16 levels).
struct PresenterAssets {
    const assets::GameAssets* game = nullptr;
    std::span<const assets::LevelAssets> levels;
    const SpriteSource* sprites = nullptr;
};

// A sprite of the view shown, as the picture placed it (Presenter::camera_debug).
struct CameraDebugSprite {
    u32 id = 0;
    u16 slot = 0;
    bool margin = false, attached = false, screen_space = false;
    bool moved = false;              // placed from an interpolated anchor
    int x = 0, y = 0, w = 0, h = 0;  // the cel on screen
    int anchor_x = 0, anchor_y = 0;  // the record position on screen
    i16 world_x = 0, world_y = 0;    // the record position in the view shown
    i16 screen_x = 0, screen_y = 0;  // as the simulation placed it in its window
};

// What the last gameplay picture's camera was (developer overlay, tests). Screen values are
// pixels of the picture, world values world pixels.
struct CameraDebug {
    bool gameplay = false;           // the last render drew a gameplay World picture (the rest is meaningless otherwise)
    u32 sim_frame = 0, sim_step = 0, level_epoch = 0;   // the view shown
    bool interpolated = false;       // the sprites between two views at `alpha`
    bool camera_interpolated = false;    // the camera too (not into a cut)
    double alpha = 0;
    double camera_x = 0, camera_y = 0;   // the play field's top-left world pixel (without the shake)
    int raster_x = 0, raster_y = 0;      // the world pixel drawn at the play field's top-left (faithful.hpp gameplay_raster)
    int view_w = 0, view_h = 0;          // the play field
    WorldRect sim;                       // the simulation's window
    WorldRect bounds;                    // the region
    WorldRect visible;                   // the world not masked black
    // The modern camera's controller at the view shown (GameplayScene::modern: screen values of
    // the simulation's window, whose top-left is world pixel sim.x0, sim.y0).
    ModernCameraView modern;
    std::vector<CameraDebugSprite> sprites;
};

class Presenter {
public:
    explicit Presenter(const PresenterAssets& assets);
    const GameplayLayers& layers() const { return layers_; }
    ~Presenter();
    Presenter(const Presenter&) = delete;
    Presenter& operator=(const Presenter&) = delete;

    // A scene as published, with the logical time at which it became the picture on screen.
    // Called in time order; a push earlier than the newest one is a discontinuity and resets
    // the history first.
    void push(const Scene& scene, LogicalTime shown_at);
    // The picture the game will publish at `at` (later than every pushed time) if nothing changes
    // until then; it replaces the one set before. Dropped by the next push, reset and
    // clear_ahead. Read only with PresenterSettings::run_ahead.
    void set_ahead(const Scene& scene, LogicalTime at);
    void clear_ahead() { has_ahead_ = false; }
    // Whether `scene` is the newest pushed picture again (such a push is a repeat, not a change).
    bool shows(const Scene& scene) const;
    // The picture for logical time `now` (now >= every pushed time; later pushes are ignored by
    // this call). With nothing pushed the picture is black.
    void render(LogicalTime now, const PresenterSettings& settings, RgbFrame& out);
    // Drops the history (and with it every camera state).
    void reset();

    std::size_t history_size() const { return count_; }
    // When the newest picture was first pushed (0 with none).
    LogicalTime newest_time() const { return count_ ? record(count_ - 1).shown_at : LogicalTime{}; }
    // The camera of the last render (gameplay false when it was not a gameplay World picture).
    const CameraDebug& camera_debug() const { return debug_; }

private:
    struct Record {
        Scene scene;
        LogicalTime shown_at{};   // first push of this picture
        LogicalTime view_at{};    // first push of its simulation view (kind, sim_frame, sim_step, epoch)
    };

    // Record count_ is the picture set ahead, when render() counts it as available.
    const Record& record(std::size_t i) const { return i == count_ && has_ahead_ ? ahead_ : history_[(head_ + i) % kPresenterHistory]; }
    // The time a simulation view was first shown when `scene` is shown at `at` after the newest record.
    LogicalTime view_time(const Scene& scene, LogicalTime at) const;
    RenderAssets assets_for(const Scene& scene) const;
    void render_gameplay_view(std::size_t at, std::size_t available, LogicalTime t, const PresenterSettings& s, RgbFrame& out);
    void fill_debug(const Scene& view, const GameplayRenderOptions& o, const RasterOrigin& raster, const WorldRect& visible);
    void render_other(std::size_t at, std::size_t available, LogicalTime t, const PresenterSettings& s, RgbFrame& out);
    // The colours of the picture at `at` while a palette fade moves them (smooth_fades); false: the faithful ones.
    bool fade_lut_at(std::size_t at, std::size_t available, LogicalTime t, const PresenterSettings& s, std::array<u32, 256>& lut) const;

    PresenterAssets assets_;
    std::vector<Record> history_;   // ring of kPresenterHistory records
    std::size_t head_ = 0, count_ = 0;
    Record ahead_;                  // valid while has_ahead_
    bool has_ahead_ = false;
    CameraDebug debug_;
    GameplayLayers layers_;
    // Scratch, kept to avoid reallocating per picture (no state between calls).
    Pose pose_;
    Scene live_;                    // the picture between a view and the one set ahead
    IndexedFrame frame_, next_frame_, layer_;
    std::vector<SpritePlacement> placements_;
};

}  // namespace pre2::render
