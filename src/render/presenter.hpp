// The enhanced presenter: published Scenes with the logical time each became the picture on
// screen -> the picture for any logical time (docs/REUSE.md sections 1.3-1.9). Port of the
// consume side of pre2_recon native/presenter.c (presenter_push, presenter_render), commit
// 314aa21537ec5cef08722405405d7ef663025fdd, on the native Scene; the camera of its own is the
// follow camera (render/follow_camera.hpp), not the reconstruction's presenter_camera.
//
// Pure presentation: it never touches the game, reads no clock and holds no globals. Its only
// state is the bounded history of distinct published pictures, each with the follow camera of
// its simulation view.
//
// Time conventions (native-presenter.md "Ownership and clocks"):
//  - A pushed scene equal to the previous one (scene_compare.hpp same_picture) is a repeat: it
//    keeps the time of its first push.
//  - Interpolation, smooth transitions and smooth fades delay the whole presentation by one gameplay frame
//    (kPresentationDelay), so both endpoints of every interval have been published; nothing is
//    extrapolated and no unpublished destination is shown.
//  - With every enhancement off and width 320 the picture is exactly
//    to_xrgb(render_faithful(newest scene pushed at or before `now`)).
//  - The picture for a time is a function of the pushed history and the settings only, not of
//    how often or at which times render() was called before.
//
// The follow camera (smooth_camera): its position is decided once per simulation view (a record
// with a new sim_frame, sim_step, level_epoch, or a new framing of the same step: the image
// revealed after a respawn or cave wipe), by follow_step from the state of the view before it,
// and kept in the history; records of the same view (palette steps, HUD copies) share it. A
// picture between two views interpolates the two cameras with the alpha of the sprite
// interpolation, so a player dragged by the camera keeps his place on screen to the pixel; across
// a cut it takes the endpoint the sprites take. The camera depends on the play field (width,
// HUD layout): the states are computed for the field of the latest render with the follow camera
// (at each push, and in render() for every record not yet computed for its field), stepping from
// the oldest record of each run of World views (a run ends at any other record; its first World
// record is seeded). Transition pictures keep the camera of the view before them (the iris
// freezes the world, a wipe covers it); a cut (the first view flagged by Scene camera_cut, a new
// level, another region, the first World view after anything else) seeds the camera, so a column
// reveal already shows the seeded framing.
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
#include "render/follow_camera.hpp"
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
    bool smooth_camera = false;       // the follow camera (render/follow_camera.hpp); implies interpolation
    bool smooth_transitions = false;  // iris, column reveal, staggered wipe, map scroll
    bool smooth_fades = false;        // palette fades blended between the published palette states
    int width = kScreenWidth;         // gameplay output width, even, 320..2048 (presentation only)
    BackdropPolicy backdrop = BackdropPolicy::Black;
    HudLayout hud = HudLayout::Anchored;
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

// The follow camera's view of a Scene (a Gameplay scene with a World image) for a play field of
// view_w x view_h; `cut` is left false (it depends on the view before).
FollowView follow_view(const Scene& scene, int view_w, int view_h);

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
    bool follow = false;             // the follow camera was in force (GameplayRenderOptions::free_camera)
    u32 sim_frame = 0, sim_step = 0, level_epoch = 0;   // the view shown
    bool interpolated = false;       // the sprites between two views at `alpha`
    bool camera_interpolated = false;    // the camera too (not into a cut)
    double alpha = 0;
    double camera_x = 0, camera_y = 0;   // the play field's top-left world pixel (without the shake)
    int raster_x = 0, raster_y = 0;      // the world pixel drawn at the play field's top-left (faithful.hpp gameplay_raster)
    int shake = 0;                       // rows the picture shows the world higher for the camera shake (free camera)
    int view_w = 0, view_h = 0;          // the play field
    WorldRect sim;                       // the simulation's window
    WorldRect coverage;                  // where the scene's lists are complete
    WorldRect bounds;                    // the region
    WorldRect visible;                   // the world not masked black
    FollowBands bands;                   // follow camera only
    int fall_line = 0;                   // the air band's bottom row in force (follow camera)
    bool subject = false;
    double subject_x = 0, subject_y = 0; // the player's record position (feet), interpolated like his sprite
    bool grounded = false, flying = false, held = false;
    double catch_x = 0, catch_y = 0;     // the catch-up speeds of the view shown
    FollowState from, to;                // the follow states of the interval's views (equal when not interpolated)
    std::vector<CameraDebugSprite> sprites;
};

class Presenter {
public:
    explicit Presenter(const PresenterAssets& assets);
    ~Presenter();
    Presenter(const Presenter&) = delete;
    Presenter& operator=(const Presenter&) = delete;

    // A scene as published, with the logical time at which it became the picture on screen.
    // Called in time order; a push earlier than the newest one is a discontinuity and resets
    // the history first.
    void push(const Scene& scene, LogicalTime shown_at);
    // The picture for logical time `now` (now >= every pushed time; later pushes are ignored by
    // this call). With nothing pushed the picture is black.
    void render(LogicalTime now, const PresenterSettings& settings, RgbFrame& out);
    // Drops the history (and with it every camera state).
    void reset();

    std::size_t history_size() const { return count_; }
    // The camera of the last render (gameplay false when it was not a gameplay World picture).
    const CameraDebug& camera_debug() const { return debug_; }

private:
    struct Record {
        Scene scene;
        LogicalTime shown_at{};   // first push of this picture
        LogicalTime view_at{};    // first push of its simulation view (kind, sim_frame, sim_step, epoch)
        // The follow camera of this record's view for a play field follow_w x follow_h
        // (follow_ok false: not computed for any field yet; follow.valid false: not a World view).
        bool follow_ok = false;
        int follow_w = 0, follow_h = 0;
        bool follow_cut = false;  // the state was seeded at a cut (no interpolation into it)
        FollowState follow;
    };

    const Record& record(std::size_t i) const { return history_[(head_ + i) % kPresenterHistory]; }
    Record& record(std::size_t i) { return history_[(head_ + i) % kPresenterHistory]; }
    RenderAssets assets_for(const Scene& scene) const;
    // The follow states of records [0, count) for a w x h play field, oldest first.
    void update_follow(std::size_t count, int w, int h);
    void follow_record(std::size_t k, int w, int h);
    void render_gameplay_view(std::size_t at, std::size_t available, LogicalTime t, const PresenterSettings& s, RgbFrame& out);
    void fill_debug(const Record& shown, const Record& from, const Record& to, const GameplayRenderOptions& o, const RasterOrigin& raster,
                    const WorldRect& visible, bool follow);
    void render_other(std::size_t at, std::size_t available, LogicalTime t, const PresenterSettings& s, RgbFrame& out);
    // The colours of the picture at `at` while a palette fade moves them (smooth_fades); false: the faithful ones.
    bool fade_lut_at(std::size_t at, std::size_t available, LogicalTime t, const PresenterSettings& s, std::array<u32, 256>& lut) const;

    PresenterAssets assets_;
    std::vector<Record> history_;   // ring of kPresenterHistory records
    std::size_t head_ = 0, count_ = 0;
    int follow_w_ = 0, follow_h_ = 0;   // the play field of the latest render with the follow camera (0: none yet)
    CameraDebug debug_;
    // Scratch, kept to avoid reallocating per picture (no state between calls).
    Pose pose_;
    IndexedFrame frame_, next_frame_, layer_;
    std::vector<SpritePlacement> placements_;
};

}  // namespace pre2::render
