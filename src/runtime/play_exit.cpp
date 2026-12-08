// The exit sequence as an explicit machine: LevelTransitionStart, ItemTallyPath, LevelExitNoTally
// (recon c/level.c) and AnimateTallyPotFlame. timing.md 7 ("Exit walk-in / slide / walk-off": F;
// "Item tally count-up": R; "Iris close": R).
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

constexpr u16 kExitTargetX = 0x3C;
constexpr u16 kExitTargetY = 0xAF;
constexpr u8 kExitMusicSlot = 0x0F;
constexpr u16 kSoundTallyItem = 8;
constexpr unsigned kFlightCount = 0x14;       // draw-list slots 55..74 (ds:52E8h)
constexpr u16 kTallyItemFrameBase = 0x6E;
constexpr u16 kFlightLandY = 0x91;
constexpr u16 kFlightStartX = 0x9B;
constexpr u16 kPotStopX = 0x9B;
constexpr i16 kWalkOffEndX = -0x34;

// The three props of the exit scene: RenderSlot2..4 (the pot, its lid, the flame).
constexpr unsigned kPropPot = kSlotProjectile0;
constexpr unsigned kPropLid = kSlotProjectile0 + 1;
constexpr unsigned kPropFlame = kSlotProjectile0 + 2;

SlotHeader& prop(Sim& g, unsigned slot) { return g.st.slots.header(slot); }

void move_props(Sim& g, u16 dx) {
    for (unsigned slot = kPropPot; slot <= kPropFlame; ++slot) {
        SlotHeader& h = prop(g, slot);
        h.x = static_cast<u16>(h.x - dx);
    }
}

// One step toward the exit point on one axis (the walk of LevelTransitionStart): returns the new
// coordinate; `moving` counts the axes still away from the target.
u16 walk_axis(u16 v, u16 target, u8& moving) {
    const u16 ax = static_cast<u16>(v - target);
    const u16 step = s16(ax) < 0 ? u16{0xFFFE} : u16{2};
    if (ax >= 2) {   // unsigned: a coordinate left of the target compares huge
        ++moving;
        return static_cast<u16>(v - step);
    }
    return target;
}

// The common body of the tally-scene frames: AdvancePlayerAnim, ClearDrawPage,
// AnimateTallyPotFlame, RenderTallyPanel, DrawSpriteObjects.
void tally_scene_frame(Sim& g, const FlowHooks& hooks) {
    advance_player_anim(g);
    clear_draw_page(g);
    animate_tally_pot_flame(g);
    render_tally_panel(g);
    nested_sprite_pass(g, hooks);
}

// The flight block of loc_4E3A after its retrace wait: every active flight falls (VelY + 8 while
// below 80h, Y + VelY sar 4); a flight at Y >= 91h scores its item's points, frees its slot and
// plays sound 8. Returns the flights stepped.
u16 step_tally_flights(Sim& g) {
    GameState& s = g.st;
    u16 active = 0;
    for (unsigned k = 0; k < kFlightCount; ++k) {
        PoolSlot& fl = s.slots.draw_list(k);
        if (fl.frame == kSlotFree) continue;
        u16 ax = fl.vel_y;
        if (ax < 0x80) {
            ax = static_cast<u16>(ax + 8);
            fl.vel_y = ax;
        }
        fl.y = static_cast<u16>(fl.y + sar16(ax, 4));
        ++active;
        if (fl.y < kFlightLandY) continue;
        const u16 item = static_cast<u16>((fl.frame & kFrameNumberMask) - kTallyItemFrameBase);
        if (item >= tables::kBonusItemClass.size()) unreachable_quirk("ItemTallyPath: flight frame outside BonusItemClass");
        const u8 cls = tables::kBonusItemClass[item];
        if (cls >= tables::kBonusPointTable.size()) unreachable_quirk("ItemTallyPath: hazard item class read past BonusPointTable");
        const u32 score = ((static_cast<u32>(s.game.score_high) << 16) | s.game.score_low) + tables::kBonusPointTable[cls];
        s.game.score_low = static_cast<u16>(score);
        s.game.score_high = static_cast<u16>(score >> 16);
        set_slot_frame(g, kSlotDrawList0 + k, kSlotFree);
        start_sound_effect(g, kSoundTallyItem, AudioSource{AudioSourceKind::Record, true, s16(fl.x), s16(fl.y), static_cast<u8>(kSlotDrawList0 + k)});
    }
    return active;
}

// loc_4EBA: the next nonzero ItemTallyCounts entry from DI (wrapping, at most 71h tries); a flight
// for it in the first free slot. Returns false when every count is 0.
bool spawn_tally_flight(Sim& g) {
    GameState& s = g.st;
    u16& di = s.flow.tally_cursor;
    bool found = false;
    u8 al = 0;
    for (;;) {
        if (di >= kItemTallyCount) di = 0;
        if (s.game.item_tally_counts[di] != 0) {
            found = true;
            break;
        }
        al = static_cast<u8>(al + 1);
        if (al >= kItemTallyCount) break;
        di = static_cast<u16>(di + 1);
    }
    if (!found) return false;
    for (unsigned k = 0; k < kFlightCount; ++k) {
        PoolSlot& fl = s.slots.draw_list(k);
        if (fl.frame != kSlotFree) continue;
        set_slot_frame(g, kSlotDrawList0 + k, static_cast<u16>(di + kTallyItemFrameBase));
        fl.x = kFlightStartX;
        fl.y = 0;
        fl.vel_y = 0;
        s.game.item_tally_counts[di] = static_cast<u8>(s.game.item_tally_counts[di] - 1);
        di = static_cast<u16>(di + 1);
        break;
    }
    return true;
}

}  // namespace

// AnimateTallyPotFlame (MODULE3 cs:51F6): every 4th sprite pass, RenderSlot4Frame through 68h..6Dh.
void animate_tally_pot_flame(Sim& g) {
    if (lo8(g.st.per_life.sprite_pass_counter) & 3) return;
    SlotHeader& flame = prop(g, kPropFlame);
    u16 ax = static_cast<u16>((flame.frame & kFrameNumberMask) + 1);
    if (ax >= 0x6E) ax = 0x68;
    set_slot_frame(g, kPropFlame, ax);
}

void begin_level_exit(Sim& g) { g.st.flow.exit = ExitPhase::Start; }

Pace step_level_exit(Sim& g, const FlowHooks& hooks) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    PlayerSlot& p = s.slots.player;
    for (;;) {
        switch (f.exit) {
        case ExitPhase::Start:
            // LevelTransitionStart: the lights-off fade request, then RunIrisClose.
            // c/level.c LevelTransitionStart: the widescreen simulation's authored 320 stage first.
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
            activate_resource_slot(g, kExitMusicSlot);
            p.y = static_cast<u16>(p.y - static_cast<u16>(s.camera.camera_row << 4));
            p.x = static_cast<u16>(p.x - camera_px_x(s));
            s.camera.camera_col = 0;
            s.view.modern.fine_x = 0;
            s.camera.camera_row = 0;
            p.facing = 0;
            p.vel_x = 0;
            render_tally_panel(g);
            s.per_life.player_alt_mode_flag = 0;
            set_slot_frame(g, kSlotAttack, kSlotFree);
            p.anim_ptr = tables::kPlayerAnimWalkOut;
            f.exit = ExitPhase::Walk;
            break;
        }
        case ExitPhase::Walk: {
            advance_player_anim(g);
            u8 moving = 0;
            p.x = walk_axis(p.x, kExitTargetX, moving);
            p.y = walk_axis(p.y, kExitTargetY, moving);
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
            // The pot (64h), lid (62h) and flame (68h) enter from the right.
            prop(g, kPropPot).x = 0x168;
            prop(g, kPropPot).y = 0x0AF;
            set_slot_frame(g, kPropPot, 0x64);
            prop(g, kPropLid).x = 0x168;
            prop(g, kPropLid).y = 0x94;
            set_slot_frame(g, kPropLid, 0x62);
            prop(g, kPropFlame).x = 0x168;
            prop(g, kPropFlame).y = 0x9B;
            set_slot_frame(g, kPropFlame, 0x68);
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
            move_props(g, 3);
            if (prop(g, kPropPot).x > kPotStopX) {   // unsigned
                f.exit = ExitPhase::Pot;
                break;
            }
            if (s.game.item_total != 0) {
                // ItemTallyPath: the walk to the pot.
                p.anim_ptr = tables::kPlayerAnimTallyWalk;
                p.vel_x = 0x40;
                p.motion_shift = 2;
                f.exit = ExitPhase::Slide;
                break;
            }
            f.exit = ExitPhase::WalkOffWait1;   // LevelExitNoTally: the first WaitVerticalRetrace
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
            const u16 vx = sar16(p.vel_x, 4);
            p.x = static_cast<u16>(p.x + vx);
            if (vx != 0) {
                f.exit = ExitPhase::Slide;
                break;
            }
            p.anim_ptr = tables::kPlayerAnimTallyCheer;
            f.tally_cursor = 0;
            f.exit = ExitPhase::Tally;
            break;
        }
        case ExitPhase::Tally:
            // loc_4E3A: the frame, FlipDisplayPage, WaitVerticalRetrace (R-paced).
            tally_scene_frame(g, hooks);
            flip_display_page(g);
            f.exit = ExitPhase::TallyRetrace;
            return Pace::Retrace;
        case ExitPhase::TallyRetrace: {
            const u16 active = step_tally_flights(g);
            f.exit = ExitPhase::Tally;
            if (s.per_life.sprite_pass_counter & 7) break;   // the flight block repeats
            if (spawn_tally_flight(g)) break;
            if (active != 0) break;
            f.exit = ExitPhase::WalkOffWait1;   // loc_4F07: no flight left
            return Pace::Retrace;
        }
        case ExitPhase::WalkOffWait1:
            f.exit = ExitPhase::WalkOffWait2;   // the second WaitVerticalRetrace
            return Pace::Retrace;
        case ExitPhase::WalkOffWait2:
            p.anim_ptr = tables::kPlayerAnimWalkOut;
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
            move_props(g, 2);
            const u16 step = s16(prop(g, kPropPot).x) < 0 ? u16{3} : u16{2};
            p.x = static_cast<u16>(p.x + step);
            if (s16(prop(g, kPropPot).x) > kWalkOffEndX) {
                f.exit = ExitPhase::WalkOff;
                break;
            }
            if (s.input_log.demo_playback != 0) {
                begin_game_over_path(g);
                f.exit = ExitPhase::GameOver;
                break;
            }
            s.game.current_level = static_cast<u8>(s.game.current_level + 1);
            // quirk (level.c LevelTransitionStart, ES audit): ES is still A000h from RunIrisClose,
            // so ResetItemTally's rep stosb clears video memory; only ItemTotal (through DS) is
            // cleared and the DATA tally survives into the next level.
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
