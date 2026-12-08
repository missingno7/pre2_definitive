#include "app/game_session.hpp"

#include <algorithm>

#include "game/scene.hpp"
#include "game/sim.hpp"

namespace pre2::app {

namespace {

bool same_settings(const render::PresenterSettings& a, const render::PresenterSettings& b) {
    return a.interpolation == b.interpolation && a.smooth_camera == b.smooth_camera && a.camera_tau == b.camera_tau &&
           a.smooth_transitions == b.smooth_transitions && a.width == b.width && a.backdrop == b.backdrop && a.hud == b.hud;
}

// Whether the picture can change with the rendered time alone (between publications).
bool time_dependent(const render::PresenterSettings& s) { return s.interpolation || s.smooth_camera || s.smooth_transitions; }

}  // namespace

GameSession::GameSession(const std::filesystem::path& data_dir, const GameConfig& config, const SessionOptions& options)
    : options_(options), config_(config), source_(data_dir), store_(source_), sprites_(store_.assets().sprites) {
    levels_.reserve(kLevelCount);
    for (unsigned i = 0; i < kLevelCount; ++i) levels_.push_back(store_.load_level(static_cast<int>(i)));
    render::PresenterAssets pa;
    pa.game = &store_.assets();
    pa.levels = levels_;
    pa.sprites = &sprites_;
    presenter_ = std::make_unique<render::Presenter>(pa);
    Game::Options game_options;
    game_options.direct_start = options_.direct_start;
    game_options.collect_scenes = true;
    game_ = std::make_unique<Game>(store_, config, std::move(game_options));
    publish();
    if (stats_.pushes == 0) {   // the picture on screen at start-up, whether or not it was collected
        presenter_->push(game_->scene(), game_->now());
        ++stats_.pushes;
    }
    if (options_.audio_rate > 0) open_audio(options_.audio_rate, options_.audio_channels);
    drain_audio();
}

void GameSession::open_audio(u32 rate, int channels) {
    if (audio_decided_) return;
    audio_decided_ = true;
    if (rate > 0) {
        AudioPipeConfig ac;
        ac.device_rate = rate;
        ac.channels = channels;
        ac.target_ms = options_.audio_target_ms;
        ac.volume = options_.volume;
        audio_.emplace(ac);
        for (const AudioBlock& b : early_audio_) audio_->add_block(b.start, b.pcm);
    }
    early_audio_.clear();
    early_audio_.shrink_to_fit();
}

GameSession::~GameSession() = default;

void GameSession::key(Key key, bool down) {
    game_->key_event(key, down);
    publish();   // a key event runs the play flow at once
    drain_audio();
}

void GameSession::advance(LogicalDuration dt) {
    ++stats_.steps;
    if (dt > options_.max_step) {
        dt = options_.max_step;
        ++stats_.clamped;
    }
    if (dt <= LogicalDuration{}) return;
    game_->advance(dt);
    publish();
    drain_audio();
}

void GameSession::publish() {
    for (const ScenePublication& p : game_->take_scenes()) {
        presenter_->push(p.scene, p.at);
        ++stats_.pushes;
    }
}

void GameSession::drain_audio() {
    for (const AudioBlock& b : game_->take_audio()) {
        ++stats_.audio_blocks;
        if (audio_) audio_->add_block(b.start, b.pcm);
        else if (!audio_decided_) early_audio_.push_back(b);
    }
}

void GameSession::set_presentation(const render::PresenterSettings& settings) { present_ = settings; }

const FrameView& GameSession::frame() {
    const LogicalTime now = game_->now();
    if (rendered_ && rendered_pushes_ == stats_.pushes && same_settings(rendered_settings_, present_) &&
        (rendered_at_ == now || !time_dependent(present_)))
        return view_;
    rendered_ = true;
    rendered_pushes_ = stats_.pushes;
    rendered_at_ = now;
    rendered_settings_ = present_;
    presenter_->render(now, present_, pictures_[1]);
    ++stats_.renders;
    const render::RgbFrame& old = pictures_[0];
    const render::RgbFrame& f = pictures_[1];
    if (view_.serial != 0 && old.width == f.width && old.height == f.height && old.pixel_aspect == f.pixel_aspect && old.xrgb == f.xrgb)
        return view_;
    std::swap(pictures_[0], pictures_[1]);
    ++stats_.images;
    const render::RgbFrame& shown = pictures_[0];
    view_.width = shown.width;
    view_.height = shown.height;
    view_.xrgb = shown.xrgb;
    view_.pixel_aspect = shown.pixel_aspect;
    ++view_.serial;
    return view_;
}

void GameSession::pump_audio(std::size_t device_queued_frames, std::vector<float>& out, bool& clear_device) {
    out.clear();
    clear_device = false;
    if (audio_) audio_->pump(game_->now(), device_queued_frames, out, clear_device);
}

}  // namespace pre2::app
