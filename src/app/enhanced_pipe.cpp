#include "app/enhanced_pipe.hpp"

#include <algorithm>

namespace pre2::app {

EnhancedPipe::EnhancedPipe(const audio::EngineAssets& assets, const EnhancedPipeConfig& config)
    : config_(config), engine_(assets, config.device_rate) {
    config_.channels = std::max(config_.channels, 1);
    engine_.set_music_gain(config_.music_gain);
    engine_.set_effects_gain(config_.effects_gain);
    engine_.set_spatial(config_.spatial);
}

void EnhancedPipe::add_event(const AudioEvent& event) {
    ++stats_.blocks;
    engine_.submit(event.at, engine_command(event.command),event.positioned ? event.pan : 0.0f);
}

void EnhancedPipe::set_gains(float music, float effects, bool spatial) {
    config_.music_gain = music;
    config_.effects_gain = effects;
    config_.spatial = spatial;
    engine_.set_music_gain(music);
    engine_.set_effects_gain(effects);
    engine_.set_spatial(spatial);
}

void EnhancedPipe::pump(LogicalTime now, std::size_t device_queued, std::vector<float>& out, bool& clear_device) {
    out.clear();
    clear_device = false;
    ++stats_.pumps;

    // Render the logical time since the last pump, in chunks. The frame count follows the time at
    // the device rate, scaled by the drift trim; each chunk covers exactly the time its frames
    // span, and the remainder (less than one frame) waits for the next pump.
    frames_.clear();
    const double rate = static_cast<double>(config_.device_rate);
    const double scale = 1.0 - static_cast<double>(stats_.trim) * 1e-6;
    const LogicalDuration chunk_max = LogicalDuration::from_ns(kChunkMs * 1'000'000);
    while (engine_.time() < now) {
        LogicalDuration cover = now - engine_.time();
        if (cover > chunk_max) cover = chunk_max;
        const double want = cover.seconds() * rate * scale;
        if (want < 1.0) break;
        const auto n = static_cast<std::size_t>(want);
        const double part = static_cast<double>(n) / want;
        const std::int64_t units = cover.sec * kUnitsPerSecond + cover.frac;
        const LogicalDuration covered = LogicalDuration::from_units(static_cast<std::int64_t>(static_cast<double>(units) * part));
        chunk_.assign(2 * n, 0.0f);
        engine_.render(chunk_, covered);
        frames_.insert(frames_.end(), chunk_.begin(), chunk_.end());
    }
    const std::size_t produced = frames_.size() / 2;
    if (produced == 0) return;

    clear_device = queue_.write(device_queued, frames_, 2, config_.channels, kSilence,
                                out, stats_);
}

}  // namespace pre2::app
