// The exit sequence at the end of a level: the iris closes on the hero, the hero walks to a fixed
// place on the "LEVEL COMPLETED" screen, the gas stove, the cooking pot on it and the flame slide
// in from the right, the hero slides to the pot and the items collected fall into it one by one,
// scoring as they land (the tally), then the stove and pot slide off to the left while the hero
// walks off to the right. Originals: LevelTransitionStart, ItemTallyPath, LevelExitNoTally (recon
// c/level.c), AnimateTallyPotFlame.
// level-progression.md 4, items-and-scoring.md 6, timing.md 7 (walks and slides: a gameplay frame
// per step; the tally: a display retrace per step; the iris: a retrace per step).
#include <optional>

#include "core/trap.hpp"
#include "game/player.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/sound.hpp"
#include "game/tables/items.hpp"
#include "game/tables/player.hpp"
#include "runtime/play.hpp"

namespace pre2::play {

namespace {

constexpr u8 kMusicLevelComplete = 15;      // resource slot of BRAVO.TRK

// The hero's place on the screen (screen pixels; y is the bottom of the sprite).
constexpr i16 kHeroTargetX = 60;
constexpr i16 kHeroTargetY = 175;
constexpr i16 kWalkStep = 2;

// The three props: render slots 2..4: the stove, the pot on it and the flame.
constexpr unsigned kPropStove = kSlotProjectile0;
constexpr unsigned kPropPot = kSlotProjectile0 + 1;
constexpr unsigned kPropFlame = kSlotProjectile0 + 2;
constexpr i16 kPropStartX = 360;            // off the right edge
constexpr i16 kPropStopX = 155;
constexpr i16 kPropSlideStep = 3;
constexpr i16 kPropWalkOffStep = 2;
constexpr i16 kWalkOffEndX = -52;           // the stove is off the left edge

constexpr u16 kStoveFrame = 0x64, kPotFrame = 0x62;
constexpr u16 kFlameFirstFrame = 0x68, kFlameEndFrame = 0x6E;   // the flame cycles 68h..6Dh

// The hero's slide to the pot: 4 pixels a frame at first, slowed by the hero's friction.
constexpr i16 kSlideSpeed = 0x40;           // 1/16 pixel per frame
constexpr u8 kSlideMotionShift = 2;

// The falling items (tally flights): draw-list slots 55..74.
constexpr unsigned kFlightCount = 20;
constexpr i16 kFlightStartX = 155;          // above the pot
constexpr i16 kFlightLandY = 145;           // in the pot
constexpr i16 kFlightGravity = 8;           // 1/16 pixel per frame, per frame
constexpr i16 kFlightMaxFallSpeed = 0x80;
constexpr u16 kTallyItemFrameBase = 0x6E;   // tally item i is drawn with frame 6Eh + i
constexpr unsigned kTallySpawnPeriod = 8;   // one new item every 8 sprite passes at most

SlotHeader& prop(Sim& g, unsigned slot) { return g.st.slots.header(slot); }

void move_props_left(Sim& g, i16 step) {
    for (unsigned slot = kPropStove; slot <= kPropFlame; ++slot) {
        SlotHeader& h = prop(g, slot);
        h.x -= step;
    }
}

// One step of the walk toward the hero's place, on one axis: 2 pixels toward the target, or onto
// it from at most 1 pixel past it. `moving` counts the axes still on their way.
i16 walk_axis(i16 v, i16 target, u8& moving) {
    const i16 offset = wrap16(v - target);   // positions are 16-bit
    if (offset == 0 || offset == 1) return target;
    ++moving;
    return wrap16(offset < 0 ? v + kWalkStep : v - kWalkStep);
}

// The common body of the frames after the walk: the hero's animation, the cleared page, the
// flame, the "LEVEL COMPLETED" panel, the sprites.
void tally_scene_frame(Sim& g, const FlowHooks& hooks) {
    advance_player_anim(g);
    clear_draw_page(g);
    animate_tally_pot_flame(g);
    render_tally_panel(g);
    nested_sprite_pass(g, hooks);
}

// Every falling item falls one step; an item that reaches the pot scores its points, plays the
// landing sound and is gone. Returns how many items were falling.
unsigned step_tally_flights(Sim& g) {
    GameState& s = g.st;
    unsigned falling = 0;
    for (unsigned k = 0; k < kFlightCount; ++k) {
        PoolSlot& flight = s.slots.draw_list(k);
        if (flight.is_free()) continue;
        if (flight.vel_y < kFlightMaxFallSpeed) flight.vel_y += kFlightGravity;
        flight.y += flight.vel_y >> 4;
        ++falling;
        if (flight.y < kFlightLandY) continue;
        const u16 item = static_cast<u16>(flight.frame_number() - kTallyItemFrameBase);
        if (item >= tables::kBonusItemClass.size()) unreachable_quirk("ItemTallyPath: flight frame outside BonusItemClass");
        const u8 item_class = tables::kBonusItemClass[item];
        if (item_class >= tables::kBonusPointTable.size()) unreachable_quirk("ItemTallyPath: hazard item class read past BonusPointTable");
        s.game.add_score(tables::kBonusPointTable[item_class]);
        set_slot_frame(g, kSlotDrawList0 + k, kSlotFree);
        start_sound_effect(g, Sfx::Pickup,
                           AudioSource{AudioSourceKind::Record, true, flight.x, flight.y, static_cast<u8>(kSlotDrawList0 + k)});
    }
    return falling;
}

// The next item kind still to count, searched round from the tally cursor; one of it starts to
// fall from the first free slot (none when all are busy). Returns false when everything has been
// counted.
bool spawn_tally_flight(Sim& g) {
    GameState& s = g.st;
    u16& cursor = s.flow.tally_cursor;
    bool found = false;
    for (unsigned tries = 1;; ++tries) {
        if (cursor >= kItemTallyCount) cursor = 0;
        if (s.game.item_tally_counts[cursor] != 0) {
            found = true;
            break;
        }
        if (tries >= kItemTallyCount) break;
        ++cursor;
    }
    if (!found) return false;
    for (unsigned k = 0; k < kFlightCount; ++k) {
        PoolSlot& flight = s.slots.draw_list(k);
        if (!flight.is_free()) continue;
        set_slot_frame(g, kSlotDrawList0 + k, static_cast<u16>(cursor + kTallyItemFrameBase));
        flight.x = kFlightStartX;
        flight.y = 0;
        flight.vel_y = 0;
        --s.game.item_tally_counts[cursor];
        ++cursor;
        break;
    }
    return true;
}

}  // namespace

// Original: AnimateTallyPotFlame. The flame's next frame every 4th sprite pass.
void animate_tally_pot_flame(Sim& g) {
    if (g.st.per_life.clock.sprite_pass_counter % 4 != 0) return;
    SlotHeader& flame = prop(g, kPropFlame);
    u16 next = static_cast<u16>(flame.frame_number() + 1);
    if (next >= kFlameEndFrame) next = kFlameFirstFrame;
    set_slot_frame(g, kPropFlame, next);
}

void begin_level_exit(Sim& g) { g.st.flow.exit = ExitPhase::Start; }

namespace {

// The phases of the level-end sequence, one stage each. A stage returns the pace to hand back
// (a wait, or Done at the end), or nothing to go straight on to the next phase.
using Step = std::optional<Pace>;

// The widescreen simulation goes back to the authored 320-pixel stage first; a level in the dark
// fades its lights back on during the iris.
Step exit_start(Sim& g) {
    GameState& s = g.st;
    view_stage(g);
    if (s.per_life.lights.off) {
        s.per_life.lights.fading_out = false;
        s.per_life.lights.fading_in = true;
        s.per_life.lights.fade_step = 0;
    }
    begin_iris_close(g);
    s.flow.exit = ExitPhase::Iris;
    return std::nullopt;
}

// The iris closes; then the tally panel, with the hero in screen coordinates.
Step exit_iris(Sim& g, const FlowHooks& hooks) {
    GameState& s = g.st;
    PlayerSlot& hero = s.slots.player;
    const Pace w = step_iris_close(g, hooks);
    if (w != Pace::Done) return w;
    activate_resource_slot(g, kMusicLevelComplete);
    // From here on the hero is in screen coordinates: the camera goes to the origin.
    hero.y = wrap16(hero.y - s.camera.row_px());
    hero.x = wrap16(hero.x - camera_px_x(s));
    s.camera.camera_col = 0;
    s.view.modern.fine_x = 0;
    s.camera.camera_row = 0;
    hero.facing = 0;
    hero.vel_x = 0;
    render_tally_panel(g);
    s.per_life.player.has_glider = false;
    set_slot_frame(g, kSlotOverlay, kSlotFree);
    hero.anim_cursor = tables::kPlayerAnimWalkOut;
    s.flow.exit = ExitPhase::Walk;
    return std::nullopt;
}

// The hero walks to his place on the panel; then the stove, the pot and the flame are set out.
Step exit_walk_in(Sim& g, const FlowHooks& hooks) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    PlayerSlot& hero = s.slots.player;
    if (f.exit == ExitPhase::Walk) {
        advance_player_anim(g);
        u8 moving = 0;
        hero.x = walk_axis(hero.x, kHeroTargetX, moving);
        hero.y = walk_axis(hero.y, kHeroTargetY, moving);
        f.exit_moving = moving;
        clear_draw_page(g);
        render_tally_panel(g);
        nested_sprite_pass(g, hooks);
        present_frame_begin(g);
        f.exit = ExitPhase::WalkPresent;
        return std::nullopt;
    }
    const Pace w = wait_sound_ticks(g);
    if (w != Pace::Now) return w;
    if (f.exit_moving != 0) {
        f.exit = ExitPhase::Walk;
        return std::nullopt;
    }
    prop(g, kPropStove).x = kPropStartX;
    prop(g, kPropStove).y = 175;
    set_slot_frame(g, kPropStove, kStoveFrame);
    prop(g, kPropPot).x = kPropStartX;
    prop(g, kPropPot).y = 148;
    set_slot_frame(g, kPropPot, kPotFrame);
    prop(g, kPropFlame).x = kPropStartX;
    prop(g, kPropFlame).y = 155;
    set_slot_frame(g, kPropFlame, kFlameFirstFrame);
    f.exit = ExitPhase::Pot;
    return std::nullopt;
}

// The props slide in from the right; then the hero slides to the pot, or, with nothing to
// count, two retraces and the walk-off.
Step exit_props_in(Sim& g, const FlowHooks& hooks) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    PlayerSlot& hero = s.slots.player;
    if (f.exit == ExitPhase::Pot) {
        tally_scene_frame(g, hooks);
        present_frame_begin(g);
        f.exit = ExitPhase::PotPresent;
        return std::nullopt;
    }
    const Pace w = wait_sound_ticks(g);
    if (w != Pace::Now) return w;
    move_props_left(g, kPropSlideStep);
    if (prop(g, kPropStove).x > kPropStopX) {
        f.exit = ExitPhase::Pot;
        return std::nullopt;
    }
    if (s.game.item_total != 0) {
        // Original: ItemTallyPath. The hero slides to the pot.
        hero.anim_cursor = tables::kPlayerAnimTallyWalk;
        hero.vel_x = kSlideSpeed;
        hero.motion_shift = kSlideMotionShift;
        f.exit = ExitPhase::Slide;
        return std::nullopt;
    }
    // Original: LevelExitNoTally. Nothing to count: two retraces, then the walk-off.
    f.exit = ExitPhase::WalkOffWait1;
    return Pace::Retrace;
}

// The hero slides to the pot, slowing down; stopped, he cheers and the tally begins.
Step exit_slide(Sim& g, const FlowHooks& hooks) {
    PlayFlowState& f = g.st.flow;
    PlayerSlot& hero = g.st.slots.player;
    if (f.exit == ExitPhase::Slide) {
        tally_scene_frame(g, hooks);
        present_frame_begin(g);
        f.exit = ExitPhase::SlidePresent;
        return std::nullopt;
    }
    const Pace w = wait_sound_ticks(g);
    if (w != Pace::Now) return w;
    apply_player_friction(g);
    const i16 step = hero.vel_x >> 4;
    hero.x += step;
    if (step != 0) {
        f.exit = ExitPhase::Slide;
        return std::nullopt;
    }
    hero.anim_cursor = tables::kPlayerAnimTallyCheer;
    f.tally_cursor = 0;
    f.exit = ExitPhase::Tally;
    return std::nullopt;
}

// The tally, at the display rate (frame, page flip, retrace): the items fly into the pot one
// after another until all are counted and landed.
Step exit_tally(Sim& g, const FlowHooks& hooks) {
    PlayFlowState& f = g.st.flow;
    if (f.exit == ExitPhase::Tally) {
        tally_scene_frame(g, hooks);
        flip_display_page(g);
        f.exit = ExitPhase::TallyRetrace;
        return Pace::Retrace;
    }
    const unsigned falling = step_tally_flights(g);
    f.exit = ExitPhase::Tally;
    if (g.st.per_life.clock.sprite_pass_counter % kTallySpawnPeriod != 0) return std::nullopt;
    if (spawn_tally_flight(g)) return std::nullopt;
    if (falling != 0) return std::nullopt;
    f.exit = ExitPhase::WalkOffWait1;   // all counted and landed
    return Pace::Retrace;
}

// The walk-off: the props move off to the left and the hero off to the right. At its end the next
// level, or, in a demo, the game over.
Step exit_walk_off(Sim& g, const FlowHooks& hooks) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    PlayerSlot& hero = s.slots.player;
    switch (f.exit) {
    case ExitPhase::WalkOffWait1:
        f.exit = ExitPhase::WalkOffWait2;
        return Pace::Retrace;
    case ExitPhase::WalkOffWait2:
        hero.anim_cursor = tables::kPlayerAnimWalkOut;
        f.exit = ExitPhase::WalkOff;
        return std::nullopt;
    case ExitPhase::WalkOff:
        tally_scene_frame(g, hooks);
        present_frame_begin(g);
        f.exit = ExitPhase::WalkOffPresent;
        return std::nullopt;
    default: break;
    }
    const Pace w = wait_sound_ticks(g);
    if (w != Pace::Now) return w;
    // The props move left 2 pixels a frame; the hero 2 to the right, 3 once the stove has reached
    // the left edge.
    move_props_left(g, kPropWalkOffStep);
    const i16 stove_x = prop(g, kPropStove).x;
    hero.x += stove_x < 0 ? 3 : 2;
    if (stove_x > kWalkOffEndX) {
        f.exit = ExitPhase::WalkOff;
        return std::nullopt;
    }
    if (s.input_log.demo_playback != 0) {
        begin_game_over_path(g);
        f.exit = ExitPhase::GameOver;
        return std::nullopt;
    }
    ++s.game.current_level;
    // quirk (level.c LevelTransitionStart): the original's clear of the tally counts writes to
    // video memory instead (the wrong segment); only ItemTotal is cleared and the counts survive
    // into the next level.
    reset_item_tally(s, false);
    level_finish(g);
    f.frame_restart = true;
    f.level_restart = LevelRestart::EnterLevel;
    f.exit = ExitPhase::Start;
    return Pace::Done;
}

// A demo's level end: the game over, then the front end.
Step exit_game_over(Sim& g, const FlowHooks& hooks) {
    PlayFlowState& f = g.st.flow;
    const Pace w = step_game_over_path(g, hooks);
    if (w != Pace::Done) return w;
    f.frame_restart = true;
    f.level_restart = LevelRestart::FrontEnd;
    f.exit = ExitPhase::Start;
    return Pace::Done;
}

}  // namespace

Pace step_level_exit(Sim& g, const FlowHooks& hooks) {
    for (;;) {
        Step step;
        switch (g.st.flow.exit) {
        case ExitPhase::Start: step = exit_start(g); break;
        case ExitPhase::Iris: step = exit_iris(g, hooks); break;
        case ExitPhase::Walk:
        case ExitPhase::WalkPresent: step = exit_walk_in(g, hooks); break;
        case ExitPhase::Pot:
        case ExitPhase::PotPresent: step = exit_props_in(g, hooks); break;
        case ExitPhase::Slide:
        case ExitPhase::SlidePresent: step = exit_slide(g, hooks); break;
        case ExitPhase::Tally:
        case ExitPhase::TallyRetrace: step = exit_tally(g, hooks); break;
        case ExitPhase::WalkOffWait1:
        case ExitPhase::WalkOffWait2:
        case ExitPhase::WalkOff:
        case ExitPhase::WalkOffPresent: step = exit_walk_off(g, hooks); break;
        case ExitPhase::GameOver: step = exit_game_over(g, hooks); break;
        }
        if (step) return *step;
    }
}

}  // namespace pre2::play
