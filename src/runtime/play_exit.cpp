// The exit sequence at the end of a level: the iris closes on the hero, the hero walks to a fixed
// place on the "LEVEL COMPLETED" screen, the pot, its lid and its flame slide in from the right,
// the hero slides to the pot and the items collected fall into it one by one, scoring as they
// land (the tally), then the pot slides off to the left while the hero walks off to the right. Originals: LevelTransitionStart, ItemTallyPath,
// LevelExitNoTally (recon c/level.c), AnimateTallyPotFlame.
// level-progression.md 4, items-and-scoring.md 6, timing.md 7 (walks and slides: a gameplay frame
// per step; the tally: a display retrace per step; the iris: a retrace per step).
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
constexpr u16 kSoundItemLands = 8;

// The hero's place on the screen (screen pixels; y is the bottom of the sprite).
constexpr u16 kHeroTargetX = 60;
constexpr u16 kHeroTargetY = 175;
constexpr u16 kWalkStep = 2;

// The three props: render slots 2..4.
constexpr unsigned kPropPot = kSlotProjectile0;
constexpr unsigned kPropLid = kSlotProjectile0 + 1;
constexpr unsigned kPropFlame = kSlotProjectile0 + 2;
constexpr u16 kPropStartX = 360;            // off the right edge
constexpr u16 kPotStopX = 155;
constexpr u16 kPropSlideStep = 3;
constexpr u16 kPropWalkOffStep = 2;
constexpr i16 kWalkOffEndX = -52;           // the pot is off the left edge

constexpr u16 kPotFrame = 0x64, kLidFrame = 0x62;
constexpr u16 kFlameFirstFrame = 0x68, kFlameEndFrame = 0x6E;   // the flame cycles 68h..6Dh

// The hero's slide to the pot: 4 pixels a frame at first, slowed by the hero's friction.
constexpr u16 kSlideSpeed = 0x40;           // 1/16 pixel per frame
constexpr u8 kSlideMotionShift = 2;

// The falling items (tally flights): draw-list slots 55..74.
constexpr unsigned kFlightCount = 20;
constexpr u16 kFlightStartX = 155;          // above the pot
constexpr u16 kFlightLandY = 145;           // in the pot
constexpr u16 kFlightGravity = 8;           // 1/16 pixel per frame, per frame
constexpr u16 kFlightMaxFallSpeed = 0x80;
constexpr u16 kTallyItemFrameBase = 0x6E;   // tally item i is drawn with frame 6Eh + i
constexpr unsigned kTallySpawnPeriod = 8;   // one new item every 8 sprite passes at most

SlotHeader& prop(Sim& g, unsigned slot) { return g.st.slots.header(slot); }

void move_props_left(Sim& g, u16 step) {
    for (unsigned slot = kPropPot; slot <= kPropFlame; ++slot) {
        SlotHeader& h = prop(g, slot);
        h.x = static_cast<u16>(h.x - step);
    }
}

// One step of the walk toward the hero's place, on one axis: 2 pixels toward the target, or onto
// it from at most 1 pixel past it. `moving` counts the axes still on their way.
u16 walk_axis(u16 v, u16 target, u8& moving) {
    const int offset = static_cast<i16>(v - target);   // positions are 16-bit
    if (offset == 0 || offset == 1) return target;
    ++moving;
    return static_cast<u16>(offset < 0 ? v + kWalkStep : v - kWalkStep);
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
        if (flight.frame == kSlotFree) continue;
        if (flight.vel_y < kFlightMaxFallSpeed) flight.vel_y = static_cast<u16>(flight.vel_y + kFlightGravity);
        flight.y = static_cast<u16>(flight.y + (static_cast<i16>(flight.vel_y) >> 4));
        ++falling;
        if (flight.y < kFlightLandY) continue;
        const u16 item = static_cast<u16>((flight.frame & kFrameNumberMask) - kTallyItemFrameBase);
        if (item >= tables::kBonusItemClass.size()) unreachable_quirk("ItemTallyPath: flight frame outside BonusItemClass");
        const u8 item_class = tables::kBonusItemClass[item];
        if (item_class >= tables::kBonusPointTable.size()) unreachable_quirk("ItemTallyPath: hazard item class read past BonusPointTable");
        const u32 score = ((static_cast<u32>(s.game.score_high) << 16) | s.game.score_low) + tables::kBonusPointTable[item_class];
        s.game.score_low = static_cast<u16>(score);
        s.game.score_high = static_cast<u16>(score >> 16);
        set_slot_frame(g, kSlotDrawList0 + k, kSlotFree);
        start_sound_effect(g, kSoundItemLands,
                           AudioSource{AudioSourceKind::Record, true, static_cast<i16>(flight.x), static_cast<i16>(flight.y), static_cast<u8>(kSlotDrawList0 + k)});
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
        if (flight.frame != kSlotFree) continue;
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
    if (g.st.per_life.sprite_pass_counter % 4 != 0) return;
    SlotHeader& flame = prop(g, kPropFlame);
    u16 next = static_cast<u16>((flame.frame & kFrameNumberMask) + 1);
    if (next >= kFlameEndFrame) next = kFlameFirstFrame;
    set_slot_frame(g, kPropFlame, next);
}

void begin_level_exit(Sim& g) { g.st.flow.exit = ExitPhase::Start; }

Pace step_level_exit(Sim& g, const FlowHooks& hooks) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    PlayerSlot& hero = s.slots.player;
    for (;;) {
        switch (f.exit) {
        case ExitPhase::Start:
            // The widescreen simulation goes back to the authored 320-pixel stage first; a level
            // in the dark fades its lights back on during the iris.
            view_stage(g);
            if (s.per_life.lights_off_flag != 0) {
                s.per_life.fade_out_active = 0;
                s.per_life.fade_in_active = 1;
                s.per_life.palette_fade_step = 0;
            }
            begin_iris_close(g);
            f.exit = ExitPhase::Iris;
            break;
        case ExitPhase::Iris: {
            const Pace w = step_iris_close(g, hooks);
            if (w != Pace::Done) return w;
            activate_resource_slot(g, kMusicLevelComplete);
            // From here on the hero is in screen coordinates: the camera goes to the origin.
            hero.y = static_cast<u16>(hero.y - s.camera.camera_row * 16);
            hero.x = static_cast<u16>(hero.x - camera_px_x(s));
            s.camera.camera_col = 0;
            s.view.modern.fine_x = 0;
            s.camera.camera_row = 0;
            hero.facing = 0;
            hero.vel_x = 0;
            render_tally_panel(g);
            s.per_life.player_alt_mode_flag = 0;
            set_slot_frame(g, kSlotAttack, kSlotFree);
            hero.anim_ptr = tables::kPlayerAnimWalkOut;
            f.exit = ExitPhase::Walk;
            break;
        }
        case ExitPhase::Walk: {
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
            break;
        }
        case ExitPhase::WalkPresent: {
            const Pace w = wait_sound_ticks(g);
            if (w != Pace::Now) return w;
            if (f.exit_moving != 0) {
                f.exit = ExitPhase::Walk;
                break;
            }
            prop(g, kPropPot).x = kPropStartX;
            prop(g, kPropPot).y = 175;
            set_slot_frame(g, kPropPot, kPotFrame);
            prop(g, kPropLid).x = kPropStartX;
            prop(g, kPropLid).y = 148;
            set_slot_frame(g, kPropLid, kLidFrame);
            prop(g, kPropFlame).x = kPropStartX;
            prop(g, kPropFlame).y = 155;
            set_slot_frame(g, kPropFlame, kFlameFirstFrame);
            f.exit = ExitPhase::Pot;
            break;
        }
        case ExitPhase::Pot:
            tally_scene_frame(g, hooks);
            present_frame_begin(g);
            f.exit = ExitPhase::PotPresent;
            break;
        case ExitPhase::PotPresent: {
            const Pace w = wait_sound_ticks(g);
            if (w != Pace::Now) return w;
            move_props_left(g, kPropSlideStep);
            if (prop(g, kPropPot).x > kPotStopX) {
                f.exit = ExitPhase::Pot;
                break;
            }
            if (s.game.item_total != 0) {
                // Original: ItemTallyPath. The hero slides to the pot.
                hero.anim_ptr = tables::kPlayerAnimTallyWalk;
                hero.vel_x = kSlideSpeed;
                hero.motion_shift = kSlideMotionShift;
                f.exit = ExitPhase::Slide;
                break;
            }
            // Original: LevelExitNoTally. Nothing to count: two retraces, then the walk-off.
            f.exit = ExitPhase::WalkOffWait1;
            return Pace::Retrace;
        }
        case ExitPhase::Slide:
            tally_scene_frame(g, hooks);
            present_frame_begin(g);
            f.exit = ExitPhase::SlidePresent;
            break;
        case ExitPhase::SlidePresent: {
            const Pace w = wait_sound_ticks(g);
            if (w != Pace::Now) return w;
            apply_player_friction(g);
            const int step = static_cast<i16>(hero.vel_x) >> 4;
            hero.x = static_cast<u16>(hero.x + step);
            if (step != 0) {
                f.exit = ExitPhase::Slide;
                break;
            }
            hero.anim_ptr = tables::kPlayerAnimTallyCheer;
            f.tally_cursor = 0;
            f.exit = ExitPhase::Tally;
            break;
        }
        case ExitPhase::Tally:
            // The tally runs at the display rate: frame, page flip, retrace.
            tally_scene_frame(g, hooks);
            flip_display_page(g);
            f.exit = ExitPhase::TallyRetrace;
            return Pace::Retrace;
        case ExitPhase::TallyRetrace: {
            const unsigned falling = step_tally_flights(g);
            f.exit = ExitPhase::Tally;
            if (s.per_life.sprite_pass_counter % kTallySpawnPeriod != 0) break;
            if (spawn_tally_flight(g)) break;
            if (falling != 0) break;
            f.exit = ExitPhase::WalkOffWait1;   // all counted and landed
            return Pace::Retrace;
        }
        case ExitPhase::WalkOffWait1:
            f.exit = ExitPhase::WalkOffWait2;
            return Pace::Retrace;
        case ExitPhase::WalkOffWait2:
            hero.anim_ptr = tables::kPlayerAnimWalkOut;
            f.exit = ExitPhase::WalkOff;
            break;
        case ExitPhase::WalkOff:
            tally_scene_frame(g, hooks);
            present_frame_begin(g);
            f.exit = ExitPhase::WalkOffPresent;
            break;
        case ExitPhase::WalkOffPresent: {
            const Pace w = wait_sound_ticks(g);
            if (w != Pace::Now) return w;
            // The props move left 2 pixels a frame; the hero 2 to the right, 3 once the pot has
            // reached the left edge.
            move_props_left(g, kPropWalkOffStep);
            const i16 pot_x = static_cast<i16>(prop(g, kPropPot).x);
            hero.x = static_cast<u16>(hero.x + (pot_x < 0 ? 3 : 2));
            if (pot_x > kWalkOffEndX) {
                f.exit = ExitPhase::WalkOff;
                break;
            }
            if (s.input_log.demo_playback != 0) {
                begin_game_over_path(g);
                f.exit = ExitPhase::GameOver;
                break;
            }
            ++s.game.current_level;
            // quirk (level.c LevelTransitionStart, ES audit): the original's clear of the tally
            // counts writes to video memory instead; only ItemTotal is cleared and the counts
            // survive into the next level.
            reset_item_tally(s, false);
            level_finish(g);
            f.frame_restart = true;
            f.restart_ax = 0;
            f.exit = ExitPhase::Start;
            return Pace::Done;
        }
        case ExitPhase::GameOver: {
            const Pace w = step_game_over_path(g, hooks);
            if (w != Pace::Done) return w;
            f.frame_restart = true;
            f.restart_ax = 1;
            f.exit = ExitPhase::Start;
            return Pace::Done;
        }
        }
    }
}

}  // namespace pre2::play
