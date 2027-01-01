// One gameplay frame (original: MainFrameStep, recon c/game.c) as an explicit machine, with the
// frame pacing (PresentFrame / WaitSoundTicks, c/render.c, c/sound.c), the hero's update split
// around the credits page and the pause (c/player.c), and the cave entry split around its two
// wipes (c/level.c). timing.md 4-5.
#include <cstdlib>

#include "core/keys.hpp"
#include "game/effects.hpp"
#include "game/input.hpp"
#include "game/level.hpp"
#include "game/objects.hpp"
#include "game/player.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/tables/level.hpp"
#include "game/tables/palettes.hpp"
#include "game/wind.hpp"
#include "runtime/play.hpp"
#include "runtime/screens.hpp"

namespace pre2 {

namespace {

// Component k (0..47: colour k / 3, red, green, blue) of a 16-colour palette.
u8 component(const std::array<tables::Rgb6, 16>& palette, unsigned k) {
    const tables::Rgb6& c = palette[k / 3];
    return k % 3 == 0 ? c.r : k % 3 == 1 ? c.g : c.b;
}

u8& component(assets::Rgb6& c, unsigned k) { return k % 3 == 0 ? c.r : k % 3 == 1 ? c.g : c.b; }

constexpr u16 kFrameTicks = 3;   // a gameplay frame is three timer ticks

// The timer ticks since the last frame: the distance of the two 16-bit counters, either way.
u16 frame_tick_distance(const GameState& s) {
    const int d = static_cast<i16>(s.clocks.last_frame_tick - s.clocks.timer_tick_count);
    return static_cast<u16>(d < 0 ? -d : d);
}

bool pause_key_down(const Sim& g) { return g.st.input.key_down_table[key_index(Key::P)] != 0; }

}  // namespace

bool frame_wait_over(const GameState& s) { return frame_tick_distance(s) >= kFrameTicks; }

namespace play {

// Original: StepPaletteFade (player.c). One step of the fade of colours 0..15 between the level
// palette and the dark palette (out: level to dark; in: dark to level). After n steps every colour
// component has moved n units from the source towards the target, and stays at the target once it
// reaches it. The fade ends (both flags cleared) at the first step where no component moved.
void step_palette_fade(Sim& g) {
    GameState& s = g.st;
    PerLifeBlock& pl = s.per_life;
    if (!pl.lights.fading_out && !pl.lights.fading_in) return;
    pl.lights.fade_step = static_cast<u8>(pl.lights.fade_step + 1);
    const bool fading_in = pl.lights.fading_in;
    const auto& light = tables::kLevelPaletteBank[tables::kLevelPaletteIndex[s.game.current_level]];
    const auto& from = fading_in ? tables::kDarkPalette : light;
    const auto& to = fading_in ? light : tables::kDarkPalette;
    constexpr unsigned kComponents = 16 * 3;
    // Component k after `steps` steps (the step counter is a byte: all arithmetic wraps at 256).
    auto faded = [&](unsigned k, u8 steps, bool& moving) -> u8 {
        const u8 source = component(from, k);
        const u8 target = component(to, k);
        const int difference = static_cast<i8>(static_cast<u8>(source - target));
        if (std::abs(difference) <= steps) return target;
        moving = true;
        return static_cast<u8>(difference < 0 ? source + steps : source - steps);
    };
    const u8 step = pl.lights.fade_step;
    // Presentation: this step continues the fade when the DAC held the previous step's state
    // (the state before the first step is the fade's source palette). A fade requested while the
    // DAC holds something else (the level palette under a fade-in's dark source) starts with a
    // jump, which is a cut.
    for (unsigned k = 0; k < kComponents; ++k) {
        bool unused = false;
        if (component(s.video.dac[k / 3], k) != faded(k, static_cast<u8>(step - 1), unused)) {
            g.out.palette_cut = true;
            break;
        }
    }
    bool any_moved = false;
    for (unsigned k = 0; k < kComponents; ++k) component(s.video.dac[k / 3], k) = faded(k, step, any_moved);
    if (!any_moved) {
        pl.lights.fading_out = false;
        pl.lights.fading_in = false;
    }
}

// Publish the frame and start its wait.
void present_frame_begin(Sim& g) {
    publish_frame(g);
    g.st.per_life.clock.frame_kept_pace = 0;
}

// Original: WaitSoundTicks, after its first step. Waits until three timer ticks have passed since
// the last frame (no catching up); FrameKeptPace counts a frame that was exactly on time.
Pace wait_sound_ticks(Sim& g) {
    GameState& s = g.st;
    const u16 d = frame_tick_distance(s);
    if (d < kFrameTicks) return Pace::Frame;
    if (d == kFrameTicks) ++s.per_life.clock.frame_kept_pace;
    s.clocks.last_frame_tick = s.clocks.timer_tick_count;
    return Pace::Now;
}

void nested_sprite_pass(Sim& g, const FlowHooks& hooks) {
    advance_sprite_pass(g);
    FlowEvent e;
    e.kind = FlowEventKind::NestedFrameEnd;
    e.sequence = g.st.flow.nested;
    hooks.fire(e);
}

void begin_main_frame(Sim& g) {
    PlayFlowState& f = g.st.flow;
    f.frame = FramePhase::Head;
    f.frame_restart = false;
}

// One gameplay frame. The waits inside it: the credits page's button wait (Turn), the pause
// (Turn, timing.md 5 "Pause"), the cave wipes (Retrace, timing.md 7), the level-end and death
// sequences, and the frame wait (Frame, timing.md 4).
Pace step_main_frame(Sim& g, const FlowHooks& hooks) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    for (;;) {
        switch (f.frame) {
        case FramePhase::Head: {
            note_main_frame(g);
            FlowEvent e;
            e.kind = FlowEventKind::TickBegin;
            hooks.fire(e);
            latch_modern_camera(g, true);   // the modern camera's request (project's own rule)
            refresh_view(g);   // c/game.c MainFrameStep: the region at the current camera
            update_dust(g);
            hit_with_weapons(g);
            update_objects(g);
            update_player_projectiles(g);
            update_burst_particles(g);
            tick_score_popups(g);
            update_platforms(g);
            // The start of the hero's update; an F1 / F2 key ends it for this frame (the credits,
            // the pause and the rest are skipped).
            update_player_begin(g);
            if (life_keys_end_frame(g)) {
                f.frame = FramePhase::Contacts;
                break;
            }
            f.frame = begin_try_show_credits(g) ? FramePhase::Credits : FramePhase::PauseCheck;
            break;
        }
        case FramePhase::Credits: {
            const Pace p = step_try_show_credits(g);
            if (p != Pace::Done) return p;
            draw_status_bar_background(g);   // the credits page drew over the status bar
            f.frame = FramePhase::PauseCheck;
            break;
        }
        case FramePhase::PauseCheck:
            // Original: WaitWhilePaused. P held: wait for its release, its next press, its release.
            f.frame = pause_key_down(g) ? FramePhase::PauseHeld : FramePhase::AfterPause;
            break;
        case FramePhase::PauseHeld:
            if (pause_key_down(g)) return Pace::Turn;
            f.frame = FramePhase::PauseReleased;
            break;
        case FramePhase::PauseReleased:
            if (!pause_key_down(g)) return Pace::Turn;
            f.frame = FramePhase::PausePressed;
            break;
        case FramePhase::PausePressed:
            if (pause_key_down(g)) return Pace::Turn;
            f.frame = FramePhase::AfterPause;
            break;
        case FramePhase::AfterPause:
            update_player_after_pause(g);
            f.frame = FramePhase::Contacts;
            break;
        case FramePhase::Contacts: {
            process_player_contacts(g);
            show_pickups_in_view(g);
            const CaveTriggerHit hit = try_cave_trigger_begin(g);
            if (!hit.found) {
                f.frame = FramePhase::Draw;
                break;
            }
            f.cave_index = hit.index;
            f.nested = SequenceKind::Cave;
            FlowEvent e;
            e.kind = FlowEventKind::SequenceBegin;
            e.sequence = SequenceKind::Cave;
            hooks.fire(e);
            begin_staggered_blocks(g);
            f.frame = FramePhase::CaveWipe;
            break;
        }
        case FramePhase::CaveWipe: {
            const Pace p = step_wipe(g);
            if (p != Pace::Done) return p;
            try_cave_trigger_finish(g, f.cave_index);
            {
                // The observer point follows the cave pass's DrawSpriteObjects (the end of
                // try_cave_trigger_finish), before the wind and fly updates of its tail.
                FlowEvent e;
                e.kind = FlowEventKind::NestedFrameEnd;
                e.sequence = SequenceKind::Cave;
                hooks.fire(e);
            }
            try_cave_trigger_finish_tail(g);
            begin_reveal_columns(g);
            f.frame = FramePhase::CaveReveal;
            break;
        }
        case FramePhase::CaveReveal: {
            const Pace p = step_wipe(g);
            if (p != Pace::Done) return p;
            f.nested = SequenceKind::None;
            f.frame = FramePhase::Draw;
            break;
        }
        case FramePhase::Draw:
            update_proximity_triggers(g);
            update_camera_follow(g);
            animate_tiles(g);
            redraw_overlay_tiles(g);
            build_world_scene(g);
            {
                FlowEvent e;
                e.kind = FlowEventKind::EffectParticles;
                hooks.fire(e);
            }
            step_rope_dots(g);
            advance_sprite_pass(g);
            draw_foreground_over_sprites(g);
            update_flies(g);
            step_wind(g);
            update_snow(g);
            f.frame = begin_level_state(g, hooks) ? FramePhase::LevelState : FramePhase::Hud;
            break;
        case FramePhase::LevelState: {
            const Pace p = step_level_state(g, hooks);
            if (p != Pace::Done) return p;
            if (f.frame_restart) {
                FlowEvent e;
                e.kind = FlowEventKind::LevelEnd;
                e.level_restart = f.level_restart;
                hooks.fire(e);
                f.frame = FramePhase::Head;
                return Pace::Done;   // the level loop restarts (level_restart)
            }
            FlowEvent e;
            e.kind = FlowEventKind::Respawn;
            hooks.fire(e);
            f.frame = FramePhase::Hud;
            break;
        }
        case FramePhase::Hud:
            if (!s.per_life.outcome.respawn.running()) {
                award_extra_lives(g);
                update_hud(g);
            }
            present_frame_begin(g);
            f.frame = FramePhase::Present;
            break;
        case FramePhase::Present: {
            const Pace p = wait_sound_ticks(g);
            if (p != Pace::Now) return p;
            step_palette_fade(g);
            apply_collection_rewards(g);
            update_camera_shake(g);
            FlowEvent e;
            e.kind = FlowEventKind::TickEnd;
            hooks.fire(e);
            f.frame = FramePhase::Head;
            f.frame_restart = false;
            return Pace::Done;
        }
        }
    }
}

}  // namespace play

}  // namespace pre2
