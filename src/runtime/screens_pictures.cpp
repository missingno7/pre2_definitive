// The picture sequences: ShowTitusScreen, ShowPresentTitle, the CASTLE picture of LevelRestart,
// ShowEndingPicture, and the intro picture (TryShowIntroKeyed, ShowIntroPicture, ShowIntroBody).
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

// ---- ShowTitusScreen ---------------------------------------------------------------------------

void begin_show_titus_screen(Sim& g) {
    // LoadSqzFile TITUS.SQZ: the decoded picture is g.game_assets().titus.
    begin_show_mode13_picture_fade_in(g, 0x10, ScreenPicture::Titus, 0);
    g.st.frontend.titus.phase = 1;
}

Pace step_show_titus_screen(Sim& g) {
    TitusMachine& m = g.st.frontend.titus;
    switch (m.phase) {
    case 1: {
        const Pace p = step_show_mode13_picture_fade_in(g);
        if (p != Pace::Done) return p;
        m.hold = 0;
        m.phase = 2;
        [[fallthrough]];
    }
    case 2:
        // 46h WaitVerticalRetrace (timing.md 7: TITUS hold, 70 R).
        if (m.hold < 0x46) {
            ++m.hold;
            return Pace::Retrace;
        }
        begin_fade_out_palette_to_black(g);
        m.phase = 3;
        [[fallthrough]];
    case 3: {
        const Pace p = step_fade_out_palette_to_black(g);
        if (p != Pace::Done) return p;
        m.phase = 0;
        return Pace::Done;
    }
    default: return Pace::Done;
    }
}

// ---- ShowPresentTitle ------------------------------------------------------------------------------

void begin_show_present_title(Sim& g) {
    // LoadSqzFile PRESENT.SQZ (NextFreeSegment = LevelSegment = the picture).
    begin_show_mode13_picture_fade_in(g, 0xFF, ScreenPicture::Present, 0);
    g.st.frontend.present.phase = 1;
}

Pace step_show_present_title(Sim& g) {
    FrontendState& f = g.st.frontend;
    PresentMachine& m = f.present;
    switch (m.phase) {
    case 1: {
        const Pace p = step_show_mode13_picture_fade_in(g);
        if (p != Pace::Done) return p;
        // The 320x93 logo strip over the top rows (the picture switches to the logo under the
        // already faded palette), then the 768 DAC bytes are read back into the work buffer.
        f.display.present_logo = true;
        m.k = 0;
        m.bl = lo8(mode13_picture_result(g));   // BL as fade_in_passes left it
        m.bp = 0;
        m.pass = 0;
        f.transition_kind = static_cast<u8>(TransitionKind::PaletteFade);
        f.transition_phase = static_cast<u8>(TransitionPhase::Opening);
        f.transition_step = 0;
        publish_screen(g);
        m.phase = 2;
        [[fallthrough]];
    }
    case 2:
        // loc_90DE: passes over the 300h components toward ds:ACE7h; 2 per step, a snap when the
        // difference is 1 (counted); a retrace every 52h writes, BL continuous across passes.
        for (;;) {
            if (m.k == 0x300) {
                ++m.pass;
                f.transition_step = m.pass;
                if (m.bp == 0) {   // quirk: ends on the first pass without a snap (frontend.md 2.4)
                    m.phase = 0;
                    f.transition_kind = 0;
                    publish_screen(g);
                    return Pace::Done;
                }
                m.bp = 0;
                m.k = 0;
            }
            const unsigned entry = m.k / 3u, comp = m.k % 3u;
            const tables::Rgb6 te = tables::kPresentMorphPalette[entry];
            assets::Rgb6& de = g.st.video.dac[entry];
            const u8 target = comp == 0 ? te.r : comp == 1 ? te.g : te.b;
            u8& cur = comp == 0 ? de.r : comp == 1 ? de.g : de.b;   // the work buffer equals the DAC
            const u8 d = static_cast<u8>(target - cur);
            u8 out = cur;
            if (d != 0) {
                const u8 ad = (d & 0x80) ? static_cast<u8>(-d) : d;
                if (ad < 2) {
                    ++m.bp;
                    out = target;
                } else {
                    out = static_cast<u8>(target > cur ? cur + 2 : cur - 2);
                }
            }
            cur = out;
            ++m.k;
            m.bl = static_cast<u8>(m.bl + 1);
            if (m.bl >= 0x52) {
                m.bl = 0;
                publish_screen(g);
                return Pace::Retrace;
            }
        }
    default: return Pace::Done;
    }
}

// ---- CASTLE (LevelRestart, levels 8..9 in beginner mode) ------------------------------------------

void begin_show_castle_picture(Sim& g) {
    // LoadSqzFile CASTLE.SQZ. BX at the call is SqzFileHandle (LoadSqzFile's close leaves it):
    // BX only comes back out of the fade (fades off) and LevelRestart does not read it, so 0.
    begin_show_mode13_picture_fade_in(g, 0xFF, ScreenPicture::Castle, 0);
    g.st.frontend.castle.phase = 1;
}

Pace step_show_castle_picture(Sim& g) {
    SequenceMachine& m = g.st.frontend.castle;
    switch (m.phase) {
    case 1: {
        const Pace p = step_show_mode13_picture_fade_in(g);
        if (p != Pace::Done) return p;
        begin_wait_for_button_press_release(g);
        m.phase = 2;
        [[fallthrough]];
    }
    case 2: {
        const Pace p = step_wait_for_button_press_release(g);
        if (p != Pace::Done) return p;
        m.phase = 0;
        return Pace::Done;
    }
    default: return Pace::Done;
    }
}

// ---- ShowIntroBody (TryShowIntroKeyed, ShowIntroPicture) ------------------------------------------

namespace {

void begin_show_intro_body(Sim& g) {
    FrontendState& f = g.st.frontend;
    // The first LoadSqzFile (ds:2A0C) is overwritten by the next load: no effect.
    // INT 10h AX=12h: 640x480x16, then the identity attribute palette (ds:28B0) and 16 grey DAC
    // steps 4 * i.
    bios_mode_set(g, 0x12);
    for (unsigned i = 0; i < 16; ++i) {
        const u8 v = static_cast<u8>(4 * i);
        g.st.video.dac[i] = assets::Rgb6{v, v, v};
    }
    // LEVELH: planes 0 and 1, LEVELI: planes 2 and 3, 33200 bytes each (415 rows of 80 bytes);
    // rows 415..479 stay cleared from the mode set.
    f.display.kind = ScreenKind::IntroPicture;
    f.display.picture = ScreenPicture::Intro;
    publish_screen(g);
    begin_wait_for_button_press_release(g);
    f.intro_body.phase = 1;
}

Pace step_show_intro_body(Sim& g) {
    SequenceMachine& m = g.st.frontend.intro_body;
    if (m.phase != 1) return Pace::Done;
    const Pace p = step_wait_for_button_press_release(g);
    if (p != Pace::Done) return p;
    level_video_mode(g);
    publish_screen(g);
    m.phase = 0;
    return Pace::Done;
}

}  // namespace

namespace screens_detail {

// The Ctrl + Alt + `key` gate of TryShowCredits / TryShowIntroKeyed: the three held and no other
// scan code 01h..7Eh.
bool ctrl_alt_key_gate(const Sim& g, u8 scan) {
    const Key key = static_cast<Key>(scan);
    const auto& t = g.st.input.key_down_table;
    const u8 gate = static_cast<u8>(t[key_index(Key::Ctrl)] & t[key_index(Key::Alt)] & t[key_index(key)]);
    if (gate == 0) return false;
    for (unsigned sc = 1; sc < 0x7F; ++sc) {
        if (sc == key_index(key) || sc == key_index(Key::Ctrl) || sc == key_index(Key::Alt)) continue;
        if (t[sc] != 0) return false;
    }
    return true;
}

}  // namespace screens_detail

bool begin_try_show_intro_keyed(Sim& g) {
    if (!ctrl_alt_key_gate(g, static_cast<u8>(Key::E))) return false;   // CF = 1
    begin_show_intro_body(g);
    return true;
}

Pace step_try_show_intro_keyed(Sim& g) { return step_show_intro_body(g); }

bool begin_show_intro_picture(Sim& g) {
    if (g.cfg.clock_year < 0x07CA) return false;   // before 1994: CF = 1
    begin_show_intro_body(g);
    return true;
}

Pace step_show_intro_picture(Sim& g) { return step_show_intro_body(g); }

// ---- ShowEndingPicture (EndSignal FFh) ----------------------------------------------------------

void begin_show_ending_picture(Sim& g) {
    level_video_mode(g);
    // LoadSqzFile THEEND.SQZ (NextFreeSegment = SceneHeapBase, LevelSegment = the picture).
    begin_show_mode13_picture_fade_in(g, 0x10, ScreenPicture::TheEnd, 0);
    g.st.frontend.ending.phase = 1;
}

Pace step_show_ending_picture(Sim& g) {
    SequenceMachine& m = g.st.frontend.ending;
    switch (m.phase) {
    case 1: {
        const Pace p = step_show_mode13_picture_fade_in(g);
        if (p != Pace::Done) return p;
        begin_wait_for_button_press_release(g);
        m.phase = 2;
        [[fallthrough]];
    }
    case 2: {
        const Pace p = step_wait_for_button_press_release(g);
        if (p != Pace::Done) return p;
        begin_fade_out_palette_to_black(g);
        m.phase = 3;
        [[fallthrough]];
    }
    case 3: {
        const Pace p = step_fade_out_palette_to_black(g);
        if (p != Pace::Done) return p;
        if (!begin_show_intro_picture(g)) {   // CF is not tested by the caller
            m.phase = 0;
            return Pace::Done;
        }
        m.phase = 4;
        [[fallthrough]];
    }
    case 4: {
        const Pace p = step_show_intro_picture(g);
        if (p != Pace::Done) return p;
        m.phase = 0;
        return Pace::Done;
    }
    default: return Pace::Done;
    }
}

unsigned ending_restart_value(const Sim&) { return 1; }

}  // namespace pre2
