#include "app/game_session.hpp"

#include <algorithm>

#include "game/scene.hpp"
#include "game/sim.hpp"
#include "render/faithful.hpp"

namespace pre2::app {

namespace {

bool same_picture(const render::IndexedFrame& a, const render::IndexedFrame& b) {
    return a.width == b.width && a.height == b.height && a.blank == b.blank && a.palette == b.palette && a.pixels == b.pixels;
}

}  // namespace

GameSession::GameSession(const std::filesystem::path& data_dir, const GameConfig& config, const SessionOptions& options)
    : options_(options), source_(data_dir), store_(source_), sprites_(store_.assets().sprites) {
    levels_.reserve(kLevelCount);
    for (unsigned i = 0; i < kLevelCount; ++i) levels_.push_back(store_.load_level(static_cast<int>(i)));
    Game::Options game_options;
    game_options.direct_start = options_.direct_start;
    game_ = std::make_unique<Game>(store_, config, std::move(game_options));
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
    dirty_ = true;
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
    // The scene can only change when the program steps, i.e. after a timer tick, a retrace or
    // a key event; an advance that crossed none (or only audio blocks) left it as it was.
    const Scheduler& sc = game_->scheduler();
    if (sc.turn_serial != seen_turn_ || sc.retrace_count != seen_retrace_) {
        seen_turn_ = sc.turn_serial;
        seen_retrace_ = sc.retrace_count;
        dirty_ = true;
    }
    drain_audio();
}

void GameSession::drain_audio() {
    for (const AudioBlock& b : game_->take_audio()) {
        ++stats_.audio_blocks;
        if (audio_) audio_->add_block(b.start, b.pcm);
        else if (!audio_decided_) early_audio_.push_back(b);
    }
}

const FrameView& GameSession::frame() {
    if (!dirty_ && view_.serial != 0) return view_;
    dirty_ = false;
    const Scene& scene = game_->scene();
    render::RenderAssets ra;
    ra.game = &store_.assets();
    ra.sprites = &sprites_;
    ra.level = scene.level < levels_.size() ? &levels_[scene.level] : nullptr;
    render::render_faithful(scene, ra, frames_[1]);
    ++stats_.renders;
    if (view_.serial != 0 && same_picture(frames_[0], frames_[1])) return view_;
    std::swap(frames_[0], frames_[1]);
    const render::IndexedFrame& f = frames_[0];
    xrgb_.resize(static_cast<std::size_t>(f.width) * static_cast<std::size_t>(f.height));
    render::to_xrgb(f, xrgb_);
    ++stats_.images;
    view_.width = f.width;
    view_.height = f.height;
    view_.xrgb = xrgb_;
    // Every picture is shown 4:3: 320x200 -> 5:6 pixels, 640x480 -> square.
    view_.pixel_aspect = f.width > 0 ? (4.0 / 3.0) * static_cast<double>(f.height) / static_cast<double>(f.width) : 1.0;
    ++view_.serial;
    return view_;
}

void GameSession::pump_audio(std::size_t device_queued_frames, std::vector<float>& out, bool& clear_device) {
    out.clear();
    clear_device = false;
    if (audio_) audio_->pump(game_->now(), device_queued_frames, out, clear_device);
}

}  // namespace pre2::app
