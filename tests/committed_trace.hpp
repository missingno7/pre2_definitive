#pragma once

#include <array>
#include <definitive/step_trace.hpp>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "runtime/game.hpp"

namespace pre2::test {

// The runtime determinism summary's simulation fields, also used during run-ahead tests.
template <class Add>
void simulation_fields(const GameState& s, Add add) {
    add(s.clocks.timer_tick_count, s.clocks.last_frame_tick, s.rng.random_seed, s.game.current_level, s.game.lives,
        static_cast<u16>(s.game.score), static_cast<u16>(s.game.score >> 16), s.game.item_total,
        s.input_log.input_log_cursor, s.input_log.demo_playback, s.audio.sound_state, s.slots.player.x,
        s.slots.player.y, s.slots.player.frame, s.camera.camera_col, s.camera.camera_row,
        s.per_life.clock.sprite_pass_counter, static_cast<u8>(s.per_life.outcome.game_end), s.per_life.health.hearts,
        s.flow.program, s.flow.frame);
}

inline u64 scene_digest(const Scene& scene) {
    def::Digest digest;
    const auto add = [&](auto... values) { (digest.add(values), ...); };
    add(scene.kind, scene.sim_frame, scene.sim_step, scene.level, scene.level_epoch, scene.blank,
        scene.transition.kind, scene.transition.phase, scene.transition.step, scene.transition.radius);
    const auto& g = scene.game;
    add(g.surface, g.camera_x, g.camera_y, g.fine_scroll, g.shake_rows, g.view_width, g.view_height, g.camera_cut,
        g.room, g.anim_phase, scene.screen.kind, scene.screen.scroll.x, scene.screen.scroll.y,
        scene.screen.scroll.bottom, scene.screen.scroll.crest_x, scene.screen.scroll.caption_visible);
    for (const auto& rgb : scene.palette) add(rgb.r, rgb.g, rgb.b);
    for (const auto& tile : g.paints) add(tile.valid, tile.tile, tile.tile_class, tile.backdrop_x, tile.backdrop_y);
    add(g.sprites.size());
    for (const auto& s : g.sprites)
        add(s.slot, s.id, s.frame, s.mirror, s.pass, s.blink_remaining, s.effect_step, s.screen_space,
            s.margin_only, s.world_x, s.world_y, s.screen_x, s.screen_y);
    return digest.value();
}

struct CommittedTrace {
    struct Point {
        u32 step;
        LogicalTime at;
        u64 simulation, scene;
    };
    std::vector<Point> points;
    std::vector<AudioBlock> pcm;

    void observe(const FlowEvent& e, const Game& game) {
        using enum FlowEventKind;
        if (e.kind != TickEnd && e.kind != NestedFrameEnd && e.kind != LevelEnd) return;
        const auto& state = game.state();
        def::Digest simulation;
        simulation_fields(state, [&](auto... values) { (simulation.add(values), ...); });
        const auto at = game.now();
        simulation.add(at.sec);
        simulation.add(at.frac);
        simulation.add(game.scheduler().retrace_count);
        simulation.add(state.present.sim_frame);
        simulation.add(e.kind);
        points.push_back({state.present.sim_step, at, simulation.value(), scene_digest(game.scene())});
    }

    void take_audio(Game& game) {
        const auto blocks = game.take_audio();
        pcm.insert(pcm.end(), blocks.begin(), blocks.end());
    }

    void write(std::stringstream& stream) const {
        def::StepTraceWriter writer(stream, identity, channels);
        visit([&](u32 step, const auto& row) {
            writer.record(step, row);
            return std::nullopt;
        });
        writer.finish();
    }

    std::optional<std::string> difference(std::stringstream& stream) const {
        stream.clear();
        stream.seekg(0);
        def::StepTraceReader reader(stream, identity, channels);
        if (auto mismatch = visit([&](u32 step, const auto& row) { return reader.record(step, row); }))
            return mismatch;
        return reader.finish();
    }

private:
    static constexpr std::string_view identity = "pre2-committed-1";
    static constexpr std::array<std::string_view, 3> channels{"simulation", "scene", "audio"};

    // Audio is drained at the caller's convenience. Attribute each block to the first
    // observation at or after its logical start, irrespective of how advance() was chunked.
    template <class Record>
    std::optional<std::string> visit(Record record) const {
        def::Digest audio;
        std::size_t next = 0;
        for (const auto& p : points) {
            while (next < pcm.size() && pcm[next].start <= p.at) {
                const auto& block = pcm[next++];
                audio.add(block.start.sec);
                audio.add(block.start.frac);
                for (u8 x : block.pcm) audio.add(x);
            }
            if (std::optional<std::string> mismatch = record(p.step, std::array{p.simulation, p.scene, audio.value()}))
                return mismatch;
        }
        return std::nullopt;
    }
};

}  // namespace pre2::test
