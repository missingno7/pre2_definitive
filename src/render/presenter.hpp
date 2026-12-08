// The enhanced presenter: published Scenes with the logical time each became the picture on
// screen -> the picture for any logical time (docs/REUSE.md sections 1.3-1.9). Port of the
// consume side of pre2_recon native/presenter.c (presenter_push, presenter_render), commit
// 314aa21537ec5cef08722405405d7ef663025fdd, on the native Scene.
//
// Pure presentation: it never touches the game, reads no clock and holds no globals. Its only
// state is the bounded history of distinct published pictures and the smooth-camera integrator.
//
// Time conventions (native-presenter.md "Ownership and clocks"):
//  - A pushed scene equal to the previous one (scene_compare.hpp same_picture) is a repeat: it
//    keeps the time of its first push.
//  - Interpolation, smooth transitions and smooth fades delay the whole presentation by one gameplay frame
//    (kPresentationDelay), so both endpoints of every interval have been published; nothing is
//    extrapolated and no unpublished destination is shown.
//  - With every enhancement off and width 320 the picture is exactly
//    to_xrgb(render_faithful(newest scene pushed at or before `now`)).
//  - render() depends on how often it is called only through the smooth camera, which integrates
//    over the sequence of `now` values (deterministic for a given sequence; rendering the same
//    `now` twice gives the same picture).
#pragma once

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

namespace pre2::render {

// One gameplay frame: three timer ticks (presenter.h PRESENTER_DELAY_NS).
inline constexpr LogicalDuration kPresentationDelay = kTimerTick + kTimerTick + kTimerTick;
inline constexpr int kMaxPresentWidth = 2048;
inline constexpr std::size_t kPresenterHistory = 32;   // distinct pictures kept

struct PresenterSettings {
    bool interpolation = false;       // sprite and camera interpolation between published views
    bool smooth_camera = false;       // implies interpolation; first-order follow, tau below
    double camera_tau = 0.12;         // seconds of logical time, 0..10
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
    // Drops the history and the camera state.
    void reset();

    std::size_t history_size() const { return count_; }

private:
    struct Record {
        Scene scene;
        LogicalTime shown_at{};   // first push of this picture
        LogicalTime view_at{};    // first push of its simulation view (kind, sim_frame, sim_step, epoch)
    };

    const Record& record(std::size_t i) const { return history_[(head_ + i) % kPresenterHistory]; }
    RenderAssets assets_for(const Scene& scene) const;
    void render_gameplay_view(std::size_t at, std::size_t available, LogicalTime t, const PresenterSettings& s, RgbFrame& out);
    void render_other(std::size_t at, std::size_t available, LogicalTime t, const PresenterSettings& s, RgbFrame& out);
    // The colours of the picture at `at` while a palette fade moves them (smooth_fades); false: the faithful ones.
    bool fade_lut_at(std::size_t at, std::size_t available, LogicalTime t, const PresenterSettings& s, std::array<u32, 256>& lut) const;

    PresenterAssets assets_;
    std::vector<Record> history_;   // ring of kPresenterHistory records
    std::size_t head_ = 0, count_ = 0;
    CameraFollow camera_;
    // Scratch, kept to avoid reallocating per picture (no state between calls).
    std::unique_ptr<Scene> leaving_;
    Pose pose_;
    IndexedFrame frame_, next_frame_, layer_;
};

}  // namespace pre2::render
