// One gameplay frame (original: MainFrameStep, recon c/game.c) as an explicit machine, with the
// frame pacing (PresentFrame / WaitSoundTicks, c/render.c, c/sound.c), the hero's update split
// around the credits page and the pause (c/player.c), and the cave entry split around its two
// wipes (c/level.c). timing.md 4-5.
#include "core/keys.hpp"
#include "game/effects.hpp"
#include "game/level.hpp"
#include "game/objects.hpp"
#include "game/player.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "runtime/play.hpp"
#include "runtime/screens.hpp"

namespace pre2 {

namespace {

constexpr u16 kFrameTicks = 3;   // a gameplay frame is three timer ticks

// The timer ticks since the last frame: the distance of the two 16-bit counters, either way.
u16 frame_tick_distance(const GameState& s) {
    const int d = static_cast<i16>(s.clocks.last_frame_tick - s.clocks.timer_tick_count);
    return static_cast<u16>(d < 0 ? -d : d);
}

SequenceKind sequence_of(NestedKind k) {
    switch (k) {
    case NestedKind::None: return SequenceKind::None;
    case NestedKind::Bounce: return SequenceKind::Bounce;
    case NestedKind::Exit: return SequenceKind::Exit;
    case NestedKind::Cave: return SequenceKind::Cave;
    case NestedKind::GameOver: return SequenceKind::GameOver;
    }
    return SequenceKind::None;
}

bool pause_key_down(const Sim& g) { return g.st.input.key_down_table[key_index(Key::P)] != 0; }

}  // namespace

bool frame_wait_over(const GameState& s) { return frame_tick_distance(s) >= kFrameTicks; }

namespace play {

// Original: PresentFrame. The page flip (it publishes the picture), then the start of the frame
// wait.
void present_frame_begin(Sim& g) {
    flip_display_page(g);
    g.st.per_life.frame_kept_pace = 0;
}

// Original: WaitSoundTicks, after its first step. Waits until three timer ticks have passed since
// the last frame (no catching up); FrameKeptPace counts a frame that was exactly on time.
Pace wait_sound_ticks(Sim& g) {
    GameState& s = g.st;
    const u16 d = frame_tick_distance(s);
    if (d < kFrameTicks) return Pace::Frame;
    if (d == kFrameTicks) ++s.per_life.frame_kept_pace;
    s.clocks.last_frame_tick = s.clocks.timer_tick_count;
    return Pace::Now;
}

void set_slot_frame(Sim& g, unsigned slot, u16 frame) {
    SlotHeader& h = g.st.slots.header(slot);
    const bool was_free = h.frame == kSlotFree;
    h.frame = frame;
    if (was_free != (frame == kSlotFree)) bump_slot_generation(g, slot);
}

void nested_sprite_pass(Sim& g, const FlowHooks& hooks) {
    draw_sprite_objects(g);
    FlowEvent e;
    e.kind = FlowEventKind::NestedFrameEnd;
    e.sequence = sequence_of(g.st.flow.nested);
    hooks.fire(e);
}

void begin_main_frame(Sim& g) {
    PlayFlowState& f = g.st.flow;
    f.frame = FramePhase::Head;
    f.frame_restart = false;
    f.level_state_ran_sequence = false;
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
            update_popup_ring(g);
            update_follower_slots(g);
            update_objects(g);
            update_player_projectiles(g);
            update_burst_particles(g);
            tick_score_popups(g);
            update_terrain_entities(g);
            // The start of the hero's update: false when an F1 / F2 hotkey ended it for this
            // frame (the credits, the pause and the rest are skipped).
            if (!update_player_begin(g)) {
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
            build_effect_draw_list(g);
            const CaveTriggerHit hit = try_cave_trigger_begin(g);
            if (!hit.found) {
                f.frame = FramePhase::Draw;
                break;
            }
            f.cave_index = hit.index;
            f.nested = NestedKind::Cave;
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
            f.nested = NestedKind::None;
            f.frame = FramePhase::Draw;
            break;
        }
        case FramePhase::Draw:
            update_proximity_triggers(g);
            update_camera_follow(g);
            animate_tiles(g);
            redraw_overlay_tiles(g);
            copy_ring_window_to_page(g);
            {
                FlowEvent e;
                e.kind = FlowEventKind::EffectParticles;
                hooks.fire(e);
            }
            update_effect_particles(g);
            draw_sprite_objects(g);
            draw_foreground_over_sprites(g);
            update_flies(g);
            update_wind_and_flakes(g);
            f.frame = begin_level_state(g, hooks) ? FramePhase::LevelState : FramePhase::Hud;
            break;
        case FramePhase::LevelState: {
            const Pace p = step_level_state(g, hooks);
            if (p != Pace::Done) return p;
            if (f.frame_restart) {
                FlowEvent e;
                e.kind = FlowEventKind::LevelEnd;
                e.restart_value = f.restart_value;
                hooks.fire(e);
                f.frame = FramePhase::Head;
                return Pace::Done;   // the level loop restarts with restart_value
            }
            if (f.level_state_ran_sequence) {
                FlowEvent e;
                e.kind = FlowEventKind::Respawn;
                hooks.fire(e);
            }
            f.frame = FramePhase::Hud;
            break;
        }
        case FramePhase::Hud:
            update_hud(g);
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
