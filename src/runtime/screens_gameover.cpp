// The game over screen (original: RunGameOverScreen, UpdateGameOverSprites, CopyBackdropStrip,
// SwapSpriteRecords, CopySpriteRecord). The GAME OVER picture scrolls up, the letters G A M E O V E R
// bob, and three sprites circle around the decor in the middle, passing behind and in front of it.
// Sources: pre2_recon c/screens.c; frontend.md 7, timing.md 7 (a gameplay frame, then a display
// retrace, per step; it ends after about 35 s or on fire).
//
// Render slots used: 1..8 the letters (their bob speed in screens.game_over_letter_sway), 19..22
// the decor (slot 21 animated), 31..33 the three orbiting sprites (screens.game_over_items),
// 11..12 the copies of the ones in the front half of the orbit (drawn after the decor), 11..13
// hidden at every update.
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
using play::set_slot_frame;

namespace {

enum GameOverPhase : u8 { kGameOverIdle = 0, kGameOverFrame, kGameOverFrameWait, kGameOverRetrace, kGameOverFadeOut };

constexpr unsigned kLetterSlot0 = 1;
constexpr unsigned kLetterCount = 8;
constexpr unsigned kDecorChild0 = 8;       // child slots 8..11 = render slots 19..22
constexpr unsigned kAnimatedDecorChild = 10;
constexpr unsigned kOrbiterPool0 = 8;      // pool slots 8..10 = render slots 31..33
constexpr unsigned kOrbiterCount = 3;
constexpr unsigned kFrontCopies = 2;       // at most two orbiters are in the front half

constexpr u8 kPictureScrollRows = 185;     // the picture scrolls up this far, a row per frame
constexpr u16 kTimeoutSlowTicks = 630;     // about 35 seconds

constexpr u16 kOrbitCentreX = 150;
constexpr u16 kOrbitCentreY = 309;         // bottom edge of an orbiter at the front-back boundary
// The sine table's amplitude is 64: x = 150 +- 65, y = 309 - 10 .. 309 + 9.
constexpr int kOrbitRadiusX = 65;
constexpr int kOrbitRadiusY = 10;
constexpr u8 kOrbitPhaseStep = 2;          // 128 frames per turn
constexpr u16 kOrbiterFrameBase = 0x138;

constexpr u16 kFlameFirstFrame = 0x68;     // the pot's flame (as in the exit sequence) cycles through 68h..6Dh
constexpr u16 kFlameEndFrame = 0x6E;

// Original: SwapSpriteRecords. Orbiters i and i + 1 trade places (the whole record).
void swap_orbiters(Sim& g, unsigned i) {
    GameState& s = g.st;
    bump_slot_generation(g, kSlotPool0 + kOrbiterPool0 + i);   // each slot now shows the other sprite
    bump_slot_generation(g, kSlotPool0 + kOrbiterPool0 + i + 1);
    std::swap(s.slots.pool[kOrbiterPool0 + i], s.slots.pool[kOrbiterPool0 + i + 1]);
    std::swap(s.screens.game_over_items[i], s.screens.game_over_items[i + 1]);
}

// Original: CopySpriteRecord. Orbiter i copied to child slot i (render slot 11 + i), drawn after
// the decor. The header (position, frame, blink) is what the sprite pass reads; the orbiter's own
// bytes land in the child record's body, which nothing reads before the next level start
// rewrites it (STATE_MAP "Render slot aliasing"), so they are not kept.
void copy_orbiter_to_front(Sim& g, unsigned i) {
    GameState& s = g.st;
    bump_slot_generation(g, kSlotChild0 + i);   // the child slot takes the orbiter over
    static_cast<SlotHeader&>(s.slots.children[i]) = static_cast<const SlotHeader&>(s.slots.pool[kOrbiterPool0 + i]);
}

// A script word: the next frame offset, or (negative) a jump back in bytes.
u16 next_path_word(tables::GameOverPathRef& path) {
    u16 position = path.index;
    u16 word = tables::kGameOverOrbitPaths[position];
    while (word & 0x8000) {
        position = static_cast<u16>(position + static_cast<i16>(word) / 2);
        word = tables::kGameOverOrbitPaths[position];
    }
    path.index = static_cast<u16>(position + 1);
    return word;
}

// Original: UpdateGameOverSprites.
void update_game_over_sprites(Sim& g) {
    GameState& s = g.st;
    if (s.per_life.fine_scroll < kPictureScrollRows) ++s.per_life.fine_scroll;
    if (s.per_life.sprite_pass_counter % 4 == 0) {
        u16& frame = s.slots.children[kAnimatedDecorChild].frame;
        u16 next = static_cast<u16>((frame & kFrameNumberMask) + 1);
        if (next >= kFlameEndFrame) next = kFlameFirstFrame;
        frame = next;
    }
    // The letters bob: the speed runs 1..7, then -7..7 again (a byte compare: 8 turns into -7).
    for (unsigned k = 0; k < kLetterCount; ++k) {
        SlotHeader& h = s.slots.header(kLetterSlot0 + k);
        u16& speed = s.screens.game_over_letter_sway[k];
        u16 next = static_cast<u16>(speed + 1);
        if (static_cast<i8>(next & 0xFF) >= 8) next = static_cast<u16>(1 - next);
        speed = next;
        h.y = static_cast<u16>(h.y + next);
    }
    // The orbiters move one step round the ellipse; the frame comes from their path script,
    // mirrored in the back half (moving the other way).
    for (unsigned k = 0; k < kOrbiterCount; ++k) {
        set_slot_frame(g, kSlotChild0 + k, kSlotFree);   // the front copies of the last frame
        PoolSlot& orbiter = s.slots.pool[kOrbiterPool0 + k];
        GameOverItemBody& body = s.screens.game_over_items[k];
        const int offset_x = (tables::kSineTable[body.phase] * kOrbitRadiusX) >> 6;
        orbiter.x = static_cast<u16>(offset_x + kOrbitCentreX);
        const int dy = (tables::kCosineTable[body.phase] * kOrbitRadiusY) >> 6;
        body.dy = static_cast<u16>(dy);
        orbiter.y = static_cast<u16>(body.dy + kOrbitCentreY);
        body.phase = static_cast<u8>(body.phase + kOrbitPhaseStep);
        const u16 word = next_path_word(body.path);
        set_slot_frame(g, kSlotPool0 + kOrbiterPool0 + k, static_cast<u16>((word + kOrbiterFrameBase) | (body.dy & kFrameMirror)));
    }
    // Sorted by Y, largest first: a pair out of order (equal counts as out of order) is swapped and
    // the scan restarts. The three phases stay 55h apart and the three Y values never tie over
    // the 128 phase states (checked), so the scan ends.
    for (;;) {
        bool swapped = false;
        for (unsigned i = 0; i + 1 < kOrbiterCount; ++i) {
            if (static_cast<i16>(s.slots.pool[kOrbiterPool0 + i + 1].y) >= static_cast<i16>(s.slots.pool[kOrbiterPool0 + i].y)) {
                swap_orbiters(g, i);
                swapped = true;
                break;
            }
        }
        if (!swapped) break;
    }
    // The first two, when in the front half of the orbit, move to slots drawn after the decor.
    for (unsigned i = 0; i < kFrontCopies; ++i) {
        if (static_cast<i16>(s.slots.pool[kOrbiterPool0 + i].y) >= kOrbitCentreY) {
            copy_orbiter_to_front(g, i);
            set_slot_frame(g, kSlotPool0 + kOrbiterPool0 + i, kSlotFree);
        }
    }
}

// One frame: 176 rows of the scrolled picture into the draw page (rows 176..199 keep what that
// page held), the sprites, the page flip, then the frame wait.
Pace present_game_over_frame(Sim& g) {
    draw_sprite_objects(g);
    flip_display_page(g);
    g.st.per_life.frame_kept_pace = 0;   // the frame wait's first step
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
    m.phase = kGameOverIdle;
    if (s.input_log.demo_playback != 0) return;   // a demo ends without it
    s.camera.camera_col = 0;
    s.view.modern.fine_x = 0;
    s.camera.camera_row = 0;
    s.per_life.shake_rows = 0;
    s.per_life.fine_scroll = 0;
    // GAMEOVER.SQZ. quirk: the original clears 200 rows of display memory and then copies the
    // picture after them rather than over them, so the scrolled source is 200 black rows, then
    // the picture. The file is decoded into the memory the level map used (screens.c
    // RunGameOverScreen): it overwrites the map.
    decode_picture_into_level_segment(g, g.game_assets().game_over.image, 0);
    set_dac_block_0_15(g, tables::kGameOverPalette.data());
    for (unsigned k = 0; k < kSlotCount; ++k) set_slot_frame(g, k, kSlotFree);
    // "GAMEOVER": a sprite per letter, 24 pixels apart, 48 more between the words; each letter
    // starts with its own random bob speed (the first four never 0).
    u16 x = 44;
    for (unsigned k = 0; k < kLetterCount; ++k) {
        if (k == 4) x = static_cast<u16>(x + 48);
        SlotHeader& h = s.slots.header(kLetterSlot0 + k);
        set_slot_frame(g, kLetterSlot0 + k, static_cast<u16>(static_cast<u8>(tables::kGameOverLetters[k]) + 0xB0));   // the letter sprites
        h.x = x;
        h.y = 224;
        u16 speed = static_cast<u16>(next_wind_random(g) & 7);
        if (k < 4 && speed == 0) speed = 1;
        s.screens.game_over_letter_sway[k] = speed;
        x = static_cast<u16>(x + 24);
    }
    // The decor: the pot, a sprite above it (frame 1C4h), the flame and the lid.
    struct Decor { u16 x, y, frame; };
    constexpr Decor kDecor[4] = {{150, 309, 0x64}, {151, 264, 0x1C4}, {150, 289, kFlameFirstFrame}, {150, 281, 0x62}};
    for (unsigned k = 0; k < 4; ++k) {
        ChildSlot& c = s.slots.children[kDecorChild0 + k];
        c.x = kDecor[k].x;
        c.y = kDecor[k].y;
        set_slot_frame(g, kSlotChild0 + kDecorChild0 + k, kDecor[k].frame);
    }
    constexpr u8 kPhase[kOrbiterCount] = {0x00, 0x55, 0xAA};   // a third of a turn apart
    constexpr tables::GameOverPathRef kPath[kOrbiterCount] = {tables::kGameOverOrbitPath0, tables::kGameOverOrbitPath1,
                                                               tables::kGameOverOrbitPath2};
    for (unsigned k = 0; k < kOrbiterCount; ++k) {
        s.screens.game_over_items[k].phase = kPhase[k];
        s.screens.game_over_items[k].path = kPath[k];
    }
    s.clocks.slow_tick_count = 0;
    m.phase = kGameOverFrame;
}

Pace step_run_game_over_screen(Sim& g) {
    GameState& s = g.st;
    GameOverMachine& m = s.frontend.game_over;
    for (;;) {
        switch (m.phase) {
        case kGameOverFrame:
            update_game_over_sprites(g);
            m.phase = kGameOverFrameWait;
            return present_game_over_frame(g);
        case kGameOverFrameWait:
            if (play::wait_sound_ticks(g) == Pace::Frame) return Pace::Frame;
            poll_input_state(g);
            m.phase = kGameOverRetrace;
            return Pace::Retrace;
        case kGameOverRetrace:
            // No release wait: fire held from play ends the screen after its first frame.
            if (s.clocks.slow_tick_count >= kTimeoutSlowTicks || s.input.input_fire != 0) {
                begin_fade_out_palette_to_black(g);
                m.phase = kGameOverFadeOut;
                break;
            }
            m.phase = kGameOverFrame;
            break;
        case kGameOverFadeOut: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            m.phase = kGameOverIdle;
            return Pace::Done;
        }
        default: return Pace::Done;
        }
    }
}

}  // namespace pre2
