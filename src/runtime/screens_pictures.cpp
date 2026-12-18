// The picture sequences: the TITUS and PRESENT title screens, the CASTLE picture before the last
// two beginner levels, the ending (THEEND), and the 640x480 intro picture (shown after the ending
// and by a secret key combination on the game over path).
// Sources: pre2_recon c/screens.c (ShowTitusScreen, ShowPresentTitle), c/game.c
// (restart_to_level: CASTLE), c/level.c (ShowEndingPicture), c/credits.c (TryShowIntroKeyed,
// ShowIntroPicture, ShowIntroBody); frontend.md 2, assets.md 6.4, timing.md 7.
#include "core/keys.hpp"
#include "game/scene.hpp"
#include "game/sim.hpp"
#include "game/tables/palettes.hpp"
#include "runtime/screens.hpp"

namespace pre2 {

using namespace screens_detail;

namespace {

// How many palette entries each picture's fade in and the fades after it go over.
constexpr u8 kFadeEntries16 = 16;
constexpr u8 kFadeEntriesAll = 255;

}  // namespace

// ---- TITUS ---------------------------------------------------------------------------------------

namespace {
enum TitusPhase : u8 { kTitusIdle = 0, kTitusFadeIn, kTitusHold, kTitusFadeOut };
constexpr u8 kTitusHoldRetraces = 70;   // one second
}  // namespace

// Original: ShowTitusScreen. The TITUS picture fades in, stays a second and fades out.
void begin_show_titus_screen(Sim& g) {
    begin_show_mode13_picture_fade_in(g, kFadeEntries16, ScreenPicture::Titus);
    g.st.frontend.titus.phase = kTitusFadeIn;
}

Pace step_show_titus_screen(Sim& g) {
    TitusMachine& m = g.st.frontend.titus;
    switch (m.phase) {
    case kTitusFadeIn: {
        const Pace p = step_show_mode13_picture_fade_in(g);
        if (p != Pace::Done) return p;
        m.hold = 0;
        m.phase = kTitusHold;
        [[fallthrough]];
    }
    case kTitusHold:
        if (m.hold < kTitusHoldRetraces) {
            ++m.hold;
            return Pace::Retrace;
        }
        begin_fade_out_palette_to_black(g);
        m.phase = kTitusFadeOut;
        [[fallthrough]];
    case kTitusFadeOut: {
        const Pace p = step_fade_out_palette_to_black(g);
        if (p != Pace::Done) return p;
        m.phase = kTitusIdle;
        return Pace::Done;
    }
    default: return Pace::Done;
    }
}

// ---- PRESENT -------------------------------------------------------------------------------------

namespace {
enum PresentPhase : u8 { kPresentIdle = 0, kPresentFadeIn, kPresentMorph };
constexpr u16 kMorphComponents = 3 * 256;
constexpr u8 kMorphWritesPerRetrace = 82;
}  // namespace

// Original: ShowPresentTitle. The PRESENT picture fades in; then the logo is drawn over its top
// and the whole palette morphs toward the title's own colours.
void begin_show_present_title(Sim& g) {
    begin_show_mode13_picture_fade_in(g, kFadeEntriesAll, ScreenPicture::Present);
    g.st.frontend.present.phase = kPresentFadeIn;
}

Pace step_show_present_title(Sim& g) {
    FrontendState& f = g.st.frontend;
    PresentMachine& m = f.present;
    switch (m.phase) {
    case kPresentFadeIn: {
        const Pace p = step_show_mode13_picture_fade_in(g);
        if (p != Pace::Done) return p;
        // The 320x93 logo strip over the top rows (under the palette the fade left).
        f.display.present_logo = true;
        m.k = 0;                                   // the component the morph is at
        m.writes_since_retrace = mode13_picture_last_green(g);   // starts from the fade's leftover
        m.snapped_in_pass = 0;
        m.pass = 0;
        f.transition_kind = static_cast<u8>(TransitionKind::PaletteFade);
        f.transition_phase = static_cast<u8>(TransitionPhase::Opening);
        f.transition_step = 0;
        publish_screen(g);
        m.phase = kPresentMorph;
        [[fallthrough]];
    }
    case kPresentMorph:
        // Passes over the 768 components toward the morph palette; a retrace after every 82
        // writes, counted across passes.
        for (;;) {
            if (m.k == kMorphComponents) {
                ++m.pass;
                f.transition_step = m.pass;
                if (m.snapped_in_pass == 0) {   // quirk: ends on the first pass without a snap (frontend.md 2.4)
                    m.phase = kPresentIdle;
                    f.transition_kind = 0;
                    publish_screen(g);
                    return Pace::Done;
                }
                m.snapped_in_pass = 0;
                m.k = 0;
            }
            const unsigned entry = m.k / 3u, comp = m.k % 3u;
            const tables::Rgb6 te = tables::kPresentMorphPalette[entry];
            assets::Rgb6& colour = g.st.video.dac[entry];   // the morph's work buffer is the palette
            const u8 target = comp == 0 ? te.r : comp == 1 ? te.g : te.b;
            u8& value = comp == 0 ? colour.r : comp == 1 ? colour.g : colour.b;
            if (step_morph_component(target, value)) ++m.snapped_in_pass;
            ++m.k;
            ++m.writes_since_retrace;
            if (m.writes_since_retrace >= kMorphWritesPerRetrace) {
                m.writes_since_retrace = 0;
                publish_screen(g);
                return Pace::Retrace;
            }
        }
    default: return Pace::Done;
    }
}

// ---- CASTLE (before levels 8 and 9 in beginner mode) ---------------------------------------------

namespace {
enum PictureWaitPhase : u8 { kPictureWaitIdle = 0, kPictureWaitFadeIn, kPictureWaitButton, kPictureWaitFadeOut, kPictureWaitIntro };
}  // namespace

// The beginner game ends after level 7: the CASTLE picture until a button press, then the front
// end again.
void begin_show_castle_picture(Sim& g) {
    begin_show_mode13_picture_fade_in(g, kFadeEntriesAll, ScreenPicture::Castle);
    g.st.frontend.castle.phase = kPictureWaitFadeIn;
}

Pace step_show_castle_picture(Sim& g) {
    SequenceMachine& m = g.st.frontend.castle;
    switch (m.phase) {
    case kPictureWaitFadeIn: {
        const Pace p = step_show_mode13_picture_fade_in(g);
        if (p != Pace::Done) return p;
        begin_wait_for_button_press_release(g);
        m.phase = kPictureWaitButton;
        [[fallthrough]];
    }
    case kPictureWaitButton: {
        const Pace p = step_wait_for_button_press_release(g);
        if (p != Pace::Done) return p;
        m.phase = kPictureWaitIdle;
        return Pace::Done;
    }
    default: return Pace::Done;
    }
}

// ---- the intro picture ---------------------------------------------------------------------------

namespace {

enum IntroPicturePhase : u8 { kIntroPictureIdle = 0, kIntroPictureWait };

// Original: ShowIntroBody. The 640x480 picture in 16 greys until a button press.
void begin_show_intro_body(Sim& g) {
    FrontendState& f = g.st.frontend;
    bios_mode_set(g, VideoMode::HighRes16);
    for (unsigned i = 0; i < 16; ++i) {
        const u8 v = static_cast<u8>(4 * i);
        g.st.video.dac[i] = assets::Rgb6{v, v, v};
    }
    // LEVELH holds planes 0 and 1, LEVELI planes 2 and 3, 415 rows each; rows 415..479 stay
    // black from the mode set.
    f.display.kind = ScreenKind::IntroPicture;
    f.display.picture = ScreenPicture::Intro;
    publish_screen(g);
    begin_wait_for_button_press_release(g);
    f.intro_body.phase = kIntroPictureWait;
}

Pace step_show_intro_body(Sim& g) {
    SequenceMachine& m = g.st.frontend.intro_body;
    if (m.phase != kIntroPictureWait) return Pace::Done;
    const Pace p = step_wait_for_button_press_release(g);
    if (p != Pace::Done) return p;
    level_video_mode(g);
    publish_screen(g);
    m.phase = kIntroPictureIdle;
    return Pace::Done;
}

constexpr u16 kIntroPictureFirstYear = 1994;

}  // namespace

namespace screens_detail {

bool ctrl_alt_key_gate(const Sim& g, Key key) {
    const auto& down = g.st.input.key_down_table;
    if ((down[key_index(Key::Ctrl)] & down[key_index(Key::Alt)] & down[key_index(key)]) == 0) return false;
    for (unsigned scan = 1; scan < kKeyCount - 1; ++scan) {
        if (scan == key_index(key) || scan == key_index(Key::Ctrl) || scan == key_index(Key::Alt)) continue;
        if (down[scan] != 0) return false;
    }
    return true;
}

}  // namespace screens_detail

// Original: TryShowIntroKeyed. Ctrl + Alt + E held alone on the game over path.
bool begin_try_show_intro_keyed(Sim& g) {
    if (!ctrl_alt_key_gate(g, Key::E)) return false;
    begin_show_intro_body(g);
    return true;
}

Pace step_try_show_intro_keyed(Sim& g) { return step_show_intro_body(g); }

// Original: ShowIntroPicture. After the ending, when the clock says 1994 or later.
bool begin_show_intro_picture(Sim& g) {
    if (g.cfg.clock_year < kIntroPictureFirstYear) return false;
    begin_show_intro_body(g);
    return true;
}

Pace step_show_intro_picture(Sim& g) { return step_show_intro_body(g); }

// ---- the ending ----------------------------------------------------------------------------------

// Original: ShowEndingPicture. THEEND fades in, waits for a button, fades out; then the intro
// picture (from 1994 on).
void begin_show_ending_picture(Sim& g) {
    level_video_mode(g);
    begin_show_mode13_picture_fade_in(g, kFadeEntries16, ScreenPicture::TheEnd);
    g.st.frontend.ending.phase = kPictureWaitFadeIn;
}

Pace step_show_ending_picture(Sim& g) {
    SequenceMachine& m = g.st.frontend.ending;
    switch (m.phase) {
    case kPictureWaitFadeIn: {
        const Pace p = step_show_mode13_picture_fade_in(g);
        if (p != Pace::Done) return p;
        begin_wait_for_button_press_release(g);
        m.phase = kPictureWaitButton;
        [[fallthrough]];
    }
    case kPictureWaitButton: {
        const Pace p = step_wait_for_button_press_release(g);
        if (p != Pace::Done) return p;
        begin_fade_out_palette_to_black(g);
        m.phase = kPictureWaitFadeOut;
        [[fallthrough]];
    }
    case kPictureWaitFadeOut: {
        const Pace p = step_fade_out_palette_to_black(g);
        if (p != Pace::Done) return p;
        if (!begin_show_intro_picture(g)) {
            m.phase = kPictureWaitIdle;
            return Pace::Done;
        }
        m.phase = kPictureWaitIntro;
        [[fallthrough]];
    }
    case kPictureWaitIntro: {
        const Pace p = step_show_intro_picture(g);
        if (p != Pace::Done) return p;
        m.phase = kPictureWaitIdle;
        return Pace::Done;
    }
    default: return Pace::Done;
    }
}

unsigned ending_restart_value(const Sim&) { return 1; }

}  // namespace pre2
