// RunGameOverScreen (MODULE4 cs:9B23), UpdateGameOverSprites, CopyBackdropStrip,
// SwapSpriteRecords, CopySpriteRecord.
// Sources: pre2_recon c/screens.c, src/MODULE4.ASM; frontend.md 7, timing.md 7 (F: PresentFrame,
// then R: WaitNextVerticalRetrace; timeout 276h slow ticks or fire).
//
// Render slots used (records 12h bytes at ds:4F0A): 1..8 the letters G A M E O V E R (sway
// velocity at +0Eh: screens.game_over_letter_sway), 19..22 the decor (slot 21's frame is
// GameOverAnimFrame), 31..33 the three orbiting items (screens.game_over_items), 11..12 the
// "front half" copies of the items (CopySpriteRecord), 11..13 hidden at every update.
#include <utility>

#include "game/input.hpp"
#include "game/level.hpp"
#include "game/present.hpp"
#include "game/scene.hpp"
#include "game/sim.hpp"
#include "game/tables/frontend.hpp"
#include "game/tables/math.hpp"
#include "game/tables/palettes.hpp"
#include "runtime/play.hpp"
#include "runtime/screens.hpp"

namespace pre2 {

using namespace screens_detail;

namespace {

constexpr unsigned kLetterSlot0 = 1;
constexpr unsigned kItemPool0 = 8;     // pool[8..10] = slots 31..33
constexpr unsigned kItemCount = 3;

// SwapSpriteRecords: the 18-byte records of items i and i + 1 (the whole pool record and the
// game-over body that aliases its bytes).
void swap_item_records(Sim& g, unsigned i) {
    GameState& s = g.st;
    bump_slot_generation(g, kSlotPool0 + kItemPool0 + i);   // each slot now shows the other item
    bump_slot_generation(g, kSlotPool0 + kItemPool0 + i + 1);
    std::swap(s.slots.pool[kItemPool0 + i], s.slots.pool[kItemPool0 + i + 1]);
    std::swap(s.screens.game_over_items[i], s.screens.game_over_items[i + 1]);
}

// CopySpriteRecord of item i to child slot 11 + i. The header (X, Y, frame, blink) is what the
// sprite pass reads; the item body bytes land in the child record's body, which nothing reads
// before ResetRenderSlots rewrites it (STATE_MAP "Render slot aliasing"), so they are not kept.
void archive_item(Sim& g, unsigned i) {
    GameState& s = g.st;
    bump_slot_generation(g, kSlotChild0 + i);              // the child slot takes the item over
    static_cast<SlotHeader&>(s.slots.children[i]) = static_cast<const SlotHeader&>(s.slots.pool[kItemPool0 + i]);
}

// UpdateGameOverSprites (cs:9C9A).
void update_game_over_sprites(Sim& g) {
    GameState& s = g.st;
    if (s.per_life.fine_scroll < 0xB9) s.per_life.fine_scroll = static_cast<u8>(s.per_life.fine_scroll + 1);
    if ((lo8(s.per_life.sprite_pass_counter) & 3) == 0) {
        u16& anim = s.slots.children[10].frame;            // GameOverAnimFrame (slot 21)
        u16 ax = static_cast<u16>((anim & 0x1FFF) + 1);
        if (ax >= 0x6E) ax = 0x68;
        anim = ax;
    }
    for (unsigned k = 0; k < 8; ++k) {                     // the letters sway
        SlotHeader& h = s.slots.header(kLetterSlot0 + k);
        u16& sway = s.screens.game_over_letter_sway[k];
        u16 ax = static_cast<u16>(sway + 1);
        if (static_cast<i8>(lo8(ax)) >= 8) ax = static_cast<u16>(-ax + 1);
        sway = ax;
        h.y = static_cast<u16>(h.y + ax);
    }
    for (unsigned k = 0; k < kItemCount; ++k) {            // the items orbit
        set_slot_frame(g, kSlotChild0 + k, 0xFFFF);        // [si - 164h]: slot 11 + k, frame
        PoolSlot& item = s.slots.pool[kItemPool0 + k];
        GameOverItemBody& body = s.screens.game_over_items[k];
        i32 p = static_cast<i32>(tables::kSineTable[body.phase]) * 0x41;   // imul: DX:AX
        p >>= 6;                                                             // six sar/rcr pairs
        item.x = static_cast<u16>(static_cast<u16>(p) + 0x96);
        p = static_cast<i32>(tables::kCosineTable[body.phase]) * 0x0A;
        p >>= 6;
        body.dy = static_cast<u16>(p);
        item.y = static_cast<u16>(body.dy + 0x135);
        body.phase = static_cast<u8>(body.phase + 2);
        u16 idx = body.path.index;
        u16 ax = tables::kGameOverOrbitPaths[idx];
        while (ax & 0x8000) {                              // a negative word: relative byte jump
            idx = static_cast<u16>(idx + static_cast<i16>(ax) / 2);
            ax = tables::kGameOverOrbitPaths[idx];
        }
        set_slot_frame(g, kSlotPool0 + kItemPool0 + k, static_cast<u16>(static_cast<u16>(ax + 0x138) | (body.dy & 0x8000)));
        body.path.index = static_cast<u16>(idx + 1);
    }
    // Bubble until sorted (larger Y first): a pair whose second Y is not below the first is
    // swapped and the scan restarts. The three phases stay 55h/AAh apart, and the three Y values
    // never tie over the 128 phase states (checked), so the scan ends.
    for (;;) {
        bool swapped = false;
        for (unsigned i = 0; i + 1 < kItemCount; ++i) {
            if (static_cast<i16>(s.slots.pool[kItemPool0 + i + 1].y) >= static_cast<i16>(s.slots.pool[kItemPool0 + i].y)) {
                swap_item_records(g, i);
                swapped = true;
                break;
            }
        }
        if (!swapped) break;
    }
    // The first two (front of the orbit, Y >= 135h) move to slots 11..12 (drawn after the decor).
    for (unsigned i = 0; i < 2; ++i) {
        if (static_cast<i16>(s.slots.pool[kItemPool0 + i].y) >= 0x135) {
            archive_item(g, i);
            set_slot_frame(g, kSlotPool0 + kItemPool0 + i, 0xFFFF);
        }
    }
}

// CopyBackdropStrip + DrawSpriteObjects + PresentFrame (FlipDisplayPage, then the frame wait).
// The strip is 176 rows from 3F40h + 28h * FineScroll into the draw page (game/scene_screens.hpp
// GameOver): rows 176..199 of the page keep what that page held.
Pace present_game_over_frame(Sim& g) {
    draw_sprite_objects(g);
    flip_display_page(g);
    g.st.per_life.frame_kept_pace = 0;                     // WaitSoundTicks' first instruction
    FrontendState& f = g.st.frontend;
    f.display = ScreenScene{};
    f.display.kind = ScreenKind::GameOver;
    f.display.picture = ScreenPicture::GameOver;
    f.display.fine_scroll = g.st.per_life.fine_scroll;
    f.transition_kind = 0;
    publish_screen(g);
    return Pace::Frame;
}

}  // namespace

void begin_run_game_over_screen(Sim& g) {
    GameState& s = g.st;
    GameOverMachine& m = s.frontend.game_over;
    m.phase = 0;
    if (s.input_log.demo_playback != 0) return;            // gameplay demo: nothing to show
    s.camera.camera_col = 0;
    s.view.modern.fine_x = 0;
    s.camera.camera_row = 0;
    s.per_life.shake_rows = 0;
    s.per_life.fine_scroll = 0;
    // PageInResource(0Bh): GAMEOVER.SQZ. quirk: the 8000-byte clear at 3F40h leaves DI past it,
    // so the four planes land at 5E80h: the strip source is 200 black rows, then the picture.
    // The file is decoded at NextFreeSegment, which the life-lost path set to LevelSegment
    // (screens.c RunGameOverScreen "map = DW(DS_NextFreeSegment)"): it overwrites the map.
    decode_picture_into_level_segment(g, g.game_assets().game_over.image, 0);
    set_dac_block_0_15(g, tables::kGameOverPalette.data());   // ds:AFE8
    for (unsigned k = 0; k < kSlotCount; ++k) set_slot_frame(g, k, 0xFFFF);
    u16 sx = 0x2C;
    for (unsigned k = 0; k < 8; ++k) {                     // "GAMEOVER": one sprite per letter
        if (k == 4) sx = static_cast<u16>(sx + 0x30);
        SlotHeader& h = s.slots.header(kLetterSlot0 + k);
        set_slot_frame(g, kLetterSlot0 + k, static_cast<u16>(static_cast<u8>(tables::kGameOverLetters[k]) + 0xB0));
        h.x = sx;
        h.y = 0xE0;
        u16 r = static_cast<u16>(next_wind_random(g) & 7);
        if (k < 4 && r == 0) r = 1;                        // only the first four avoid 0
        s.screens.game_over_letter_sway[k] = r;
        sx = static_cast<u16>(sx + 0x18);
    }
    constexpr u16 kDecor[4][3] = {{0x96, 0x135, 0x64}, {0x97, 0x108, 0x1C4}, {0x96, 0x121, 0x68}, {0x96, 0x119, 0x62}};
    for (unsigned k = 0; k < 4; ++k) {                     // slots 19..22
        ChildSlot& c = s.slots.children[8 + k];
        c.x = kDecor[k][0];
        c.y = kDecor[k][1];
        set_slot_frame(g, kSlotChild0 + 8 + k, kDecor[k][2]);
    }
    constexpr u8 kPhase[3] = {0x00, 0x55, 0xAA};
    constexpr tables::GameOverPathRef kPath[3] = {tables::kGameOverOrbitPath0, tables::kGameOverOrbitPath1, tables::kGameOverOrbitPath2};
    for (unsigned k = 0; k < kItemCount; ++k) {
        s.screens.game_over_items[k].phase = kPhase[k];
        s.screens.game_over_items[k].path = kPath[k];
    }
    s.clocks.slow_tick_count = 0;
    m.phase = 1;
}

Pace step_run_game_over_screen(Sim& g) {
    GameState& s = g.st;
    GameOverMachine& m = s.frontend.game_over;
    for (;;) {
        switch (m.phase) {
        case 1:
            // loc_9C62.
            update_game_over_sprites(g);
            m.phase = 2;
            return present_game_over_frame(g);
        case 2:
            // WaitSoundTicks (recon c/render.c PresentFrame), released by the scheduler's
            // frame pace; it sets LastFrameTick.
            if (play::wait_sound_ticks(g) == Pace::Frame) return Pace::Frame;
            poll_input_state(g);
            m.phase = 3;
            return Pace::Retrace;                          // WaitNextVerticalRetrace
        case 3:
            if (s.clocks.slow_tick_count >= 0x276 || s.input.input_fire != 0) {
                begin_fade_out_palette_to_black(g);
                m.phase = 4;
                break;
            }
            m.phase = 1;
            break;
        case 4: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            m.phase = 0;
            return Pace::Done;
        }
        default: return Pace::Done;
        }
    }
}

}  // namespace pre2
