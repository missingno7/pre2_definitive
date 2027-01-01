#include "app/game_session.hpp"
#include "audio/pack.hpp"

#include <algorithm>
#include <definitive/diagnostics.hpp>
#include <exception>

#include "game/scene.hpp"
#include "game/sim.hpp"
#include "render/camera_debug.hpp"
#include "render/pack.hpp"

namespace pre2::app {

namespace {

bool same_settings(const render::PresenterSettings& a, const render::PresenterSettings& b) {
    return a.tile_levels == b.tile_levels && a.interpolation == b.interpolation &&
           a.smooth_transitions == b.smooth_transitions && a.smooth_fades == b.smooth_fades && a.run_ahead == b.run_ahead && a.width == b.width && a.backdrop == b.backdrop && a.hud == b.hud;
}

// Whether the picture can change with the rendered time alone (between publications).
bool time_dependent(const render::PresenterSettings& s) { return s.interpolation || s.smooth_transitions || s.smooth_fades; }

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
    game_options.collect_audio_events = true;
    game_options.wide_simulation_width = options_.wide_simulation_width;
    game_options.modern_camera = options_.modern_camera;
    game_options.responsive_controls = options_.responsive_controls;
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
        channels_ = channels;
        EnhancedPipeConfig ec;
        ec.device_rate = rate;
        ec.channels = channels;
        ec.target_ms = options_.audio_target_ms;
        ec.music_gain = audio_settings_.music_gain;
        ec.effects_gain = audio_settings_.effects_gain;
        ec.spatial = audio_settings_.spatial;
        try {
            enhanced_.emplace(engine_assets(store_), ec);
            enhanced_->use_music(music_packs_);
            for (const AudioEvent& e : early_events_) enhanced_->add_event(e);
        } catch (const std::exception& e) {
            enhanced_.reset();
            enhanced_error_ = e.what();   // reported by audio_status() / the shell; the original's audio plays
        }
    }
    early_audio_.clear();
    early_audio_.shrink_to_fit();
    early_events_.clear();
    early_events_.shrink_to_fit();
}

void GameSession::set_audio(const AudioSettings& settings) {
    audio_settings_ = settings;
    if (enhanced_) enhanced_->set_gains(settings.music_gain, settings.effects_gain, settings.spatial);
}

std::optional<AudioStatus> GameSession::audio_status() const {
    if (!audio_) return std::nullopt;
    AudioStatus s;
    if (using_enhanced_ && enhanced_) {
        s.stats = &enhanced_->stats();
        s.device_rate = enhanced_->device_rate();
        s.target_frames = enhanced_->target_frames();
        s.enhanced = true;
    } else {
        s.stats = &audio_->stats();
        s.device_rate = audio_->device_rate();
        s.target_frames = audio_->target_frames();
    }
    return s;
}

GameSession::~GameSession() = default;

void GameSession::set_diagnostics(def::Diagnostics* diagnostics) {
    diagnostics_ = diagnostics;
    reported_step_ = game_->state().present.sim_step;
}

void GameSession::report_steps() {
    if (!diagnostics_ || !diagnostics_->enabled) return;
    // A real advance or key may finish several sprite passes before returning.
    // The state counter includes passes that did not publish a picture.
    const u32 committed = game_->state().present.sim_step;
    while (reported_step_ != committed) diagnostics_->step(++reported_step_);
}

void GameSession::key(Key key, bool down) {
    game_->key_event(key, down);
    report_steps();
    ahead_known_ = false;
    rendered_ = false;   // the picture may change at this very instant (run_ahead)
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
    report_steps();
    publish();
    drain_audio();
}

void GameSession::publish() {
    for (const ScenePublication& p : game_->take_scenes()) {
        presenter_->push(p.scene, p.at);
        ++stats_.pushes;
        ahead_known_ = false;
    }
}

void GameSession::look_ahead() {
    if (ahead_known_ || !present_.run_ahead || !time_dependent(present_)) return;
    def::Measure timing(diagnostics_, def::Phase::predict);
    ++stats_.looks_ahead;
    ahead_known_ = game_->look_ahead(render::kPresentationDelay, ahead_, [this](const Scene& s) { return presenter_->shows(s); });
    if (ahead_known_) presenter_->set_ahead(ahead_.scene(), ahead_.at());
    else presenter_->clear_ahead();
}

void GameSession::drain_audio() {
    for (const AudioBlock& b : game_->take_audio()) {
        ++stats_.audio_blocks;
        if (audio_) audio_->add_block(b.start, b.pcm);
        else if (!audio_decided_) early_audio_.push_back(b);
    }
    for (const AudioEvent& e : game_->take_audio_events()) {
        if (e.command.kind == AudioCommandKind::SongEnd && e.command.id < music_packs_.size() &&
            audio::kSongFiles[e.command.id]) {
            last_song_ = e.command.id;
            def::PackUsage::record(audio::music_binding(*last_song_), def::PackUse::requested);
        }
        if (enhanced_) enhanced_->add_event(e);
        else if (!audio_decided_) early_events_.push_back(e);
    }
}

void GameSession::set_presentation(const render::PresenterSettings& settings) {
    present_ = settings;
    ahead_known_ = false;
}

def::PackCatalog GameSession::pack_catalog() const {
    auto catalog = render::level_pack(levels_, {&store_.assets(), nullptr, &sprites_});
    audio::declare_audio(catalog, engine_assets(store_));
    return catalog;
}

void GameSession::use_pack(std::vector<def::PackLayer> layers) {
    if (enhanced_) enhanced_->use_music({});
    packs_ = std::move(layers);
    pack_.use(nullptr, packs_);
    music_packs_.fill(nullptr);
    for (unsigned slot = 0; slot < music_packs_.size(); ++slot) {
        if (const auto* item = pack_.replacement(audio::music_binding(slot)))
            music_packs_[slot] = &item->sound;
    }
    if (enhanced_) enhanced_->use_music(music_packs_);
    has_sprite_pack_ = std::ranges::any_of(packs_, [&](const def::PackLayer& layer) {
        return std::ranges::any_of(layer.replacements, [&](const auto& entry) {
            const auto bank = entry.first >> 32;
            return bank != 3 && bank != 4 && entry.second.kind != def::PackKind::music && pack_.replacement(entry.first);
        });
    });
    available_tiles_ = 0;
    for (unsigned level = 0; level < levels_.size(); ++level) {
        bool replaces = pack_.replacement(render::level_backdrop_key(level)) != nullptr;
        for (unsigned tile = 0; !replaces && tile < assets::kTileIdCount; ++tile)
            replaces = pack_.replacement(render::level_tile_key(level, tile)) != nullptr;
        if (replaces) available_tiles_ |= 1u << level;
    }
    rendered_ = false;
}

int GameSession::resolve_pack(render::RgbFrame& image, const render::GameplayLayers& layer, LogicalTime now) {
    constexpr int backdrop = assets::kTileIdCount;
    std::array<const def::Image*, backdrop + 1> images{};
    std::array<bool, backdrop + 1> sampled{};
    const auto index_of = [&](int address) { return address < -1 ? backdrop : address / 256; };
    const bool sprites = !layer.pack.samples.empty();
    int density = layer.pack.density;
    for (const int address : layer.addresses) {
        if (address == -1) continue;
        const int index = index_of(address);
        if (sampled[index]) continue;
        sampled[index] = true;
        const auto key = index == backdrop ? render::level_backdrop_key(layer.mapped_level) :
                                              render::level_tile_key(layer.mapped_level, index);
        const int width = index == backdrop ? kScreenWidth : 16;
        const int height = index == backdrop ? kScreenHeight : 16;
        const auto* art = pack_.frame(key, width, height, {}, now.seconds(), 0);
        images[index] = art;
        if (art) {
            density = std::max(density, art->width() / width);
            def::PackUsage::record(key, def::PackUse::drawn);
        }
    }
    if (!sprites && std::ranges::none_of(images, [](auto* art) { return art != nullptr; })) return 1;
    std::array<def::Color, 256> palette;
    std::ranges::transform(layer.colours, palette.begin(), [](u32 xrgb) {
        return def::Color{u8(xrgb >> 16), u8(xrgb >> 8), u8(xrgb)};
    });
    const auto stride = image.width * density;
    enlarged_.resize(std::size_t(stride) * image.height * density);
    for (int y = 0; y < image.height * density; ++y)
        for (int x = 0; x < stride; ++x) {
            const auto offset = (y / density) * image.width + x / density;
            const auto original = image.xrgb[offset];
            u32& out = enlarged_[y * stride + x];
            out = original;
            const int address = layer.addresses.empty() ? -1 : layer.addresses[offset];
            const auto* art = address == -1 ? nullptr : images[index_of(address)];
            if (art) {
                const bool background = address < -1;
                const int width = background ? kScreenWidth : 16;
                const int height = background ? kScreenHeight : 16;
                const int texel = background ? -2 - address : address % 256;
                const int sx = ((texel % width) * density + x % density) * art->width() / (width * density);
                const int sy = ((texel / width) * density + y % density) * art->height() / (height * density);
                const auto color = art->pixel(sx, sy, palette);
                const auto mix = [&](unsigned fg, unsigned shift) {
                    return u8((fg * color.a + ((original >> shift) & 255) * (255 - color.a) + 127) / 255);
                };
                out = def::xrgb({mix(color.r, 16), mix(color.g, 8), mix(color.b, 0)});
            }
            if (sprites && layer.pack.heads[offset] >= 0) {
                const def::Color base{u8(out >> 16), u8(out >> 8), u8(out)};
                out = def::xrgb(layer.pack.color(offset, x % density, y % density, density, base, palette));
            }
        }
    image.width *= density;
    image.height *= density;
    image.xrgb.swap(enlarged_);
    return density;
}

const FrameView& GameSession::frame() {
    const LogicalTime now = game_->now();
    if (rendered_ && rendered_pushes_ == stats_.pushes && same_settings(rendered_settings_, present_) &&
        (rendered_at_ == now || (!time_dependent(present_) && !(present_.tile_levels & available_tiles_) &&
                                  !(present_.tile_levels && has_sprite_pack_))))
        return view_;
    look_ahead();
    def::Measure timing(diagnostics_, def::Phase::render);
    rendered_ = true;
    rendered_pushes_ = stats_.pushes;
    rendered_at_ = now;
    rendered_settings_ = present_;
    auto settings = present_;
    settings.tile_levels &= available_tiles_;
    if (options_.camera_debug) settings.tile_levels = 0;
    const bool packed_sprites = !options_.camera_debug && present_.tile_levels && has_sprite_pack_;
    presenter_->render(now, settings, pictures_[1], packed_sprites ? &pack_ : nullptr);
    const auto& layer = presenter_->layers();
    if (!settings.tile_levels && !packed_sprites && !enlarged_.empty()) std::vector<u32>().swap(enlarged_);
    const int density = resolve_pack(pictures_[1], layer, now);
    if (options_.camera_debug) render::draw_camera_debug(presenter_->camera_debug(), pictures_[1]);
    ++stats_.renders;
    const render::RgbFrame& old = pictures_[0];
    const render::RgbFrame& f = pictures_[1];
    if (view_.serial != 0 && density == view_.density && old.width == f.width && old.height == f.height && old.pixel_aspect == f.pixel_aspect && old.xrgb == f.xrgb)
        return view_;
    std::swap(pictures_[0], pictures_[1]);
    ++stats_.images;
    const render::RgbFrame& shown = pictures_[0];
    view_.density = density;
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
    if (!audio_) return;
    const LogicalTime now = game_->now();
    bool clear_faithful = false, clear_enhanced = false;
    const bool packed_song = last_song_ && music_packs_[*last_song_];
    const bool want_enhanced = (audio_settings_.enhanced || packed_song) && enhanced_.has_value();
    const bool need_original = !want_enhanced || !using_enhanced_ || fade_left_ > 0;
    audio_->pump(now, device_queued_frames, faithful_out_, clear_faithful, need_original);
    if (enhanced_) enhanced_->pump(now, device_queued_frames, enhanced_out_, clear_enhanced);
    else enhanced_out_.clear();

    if (want_enhanced != using_enhanced_) {
        using_enhanced_ = want_enhanced;
        if (audio_pumped_) {   // a change during play: crossfade (the very first choice is not a change)
            fade_total_ = static_cast<std::size_t>(kAudioFadeMs * 1e-3 * static_cast<double>(audio_->device_rate()));
            fade_left_ = fade_total_;
        }
    }
    audio_pumped_ = true;

    const std::vector<float>& now_out = using_enhanced_ ? enhanced_out_ : faithful_out_;
    const std::vector<float>& old_out = using_enhanced_ ? faithful_out_ : enhanced_out_;
    clear_device = using_enhanced_ ? clear_enhanced : clear_faithful;
    out = now_out;
    if (fade_left_ > 0) {
        const auto channels = static_cast<std::size_t>(std::max(channels_, 1));
        const std::size_t frames = out.size() / channels;
        for (std::size_t f = 0; f < frames && fade_left_ > 0; ++f, --fade_left_) {
            const float t = static_cast<float>(fade_total_ - fade_left_ + 1) / static_cast<float>(fade_total_);   // weight of the new path
            for (std::size_t c = 0; c < channels; ++c) {
                const std::size_t i = f * channels + c;
                const float o = i < old_out.size() ? old_out[i] : 0.0f;
                out[i] = out[i] * t + o * (1.0f - t);
            }
        }
    }
}

}  // namespace pre2::app
