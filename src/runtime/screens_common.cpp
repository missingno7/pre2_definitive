// Shared parts of the screens: publication, the video mode sets the screens make, the palette
// fades (fade to black, fade in toward a picture's palette), the full-screen picture with a fade
// in, the MENU2 picture and the wait for a button press.
// Sources: pre2_recon c/screens.c (ShowMode13PictureFadeIn, fade_in_passes, ShowPlanarPicture,
// FadeOutPaletteToBlack), c/system.c (WaitForButtonPressRelease), c/vga_bios.c (the palette a
// mode set loads), c/render.c (EnableVideoOutput / DisableVideoOutput); frontend.md 2.5,
// assets.md 6.3-6.5, timing.md 7.
#include <algorithm>
#include <memory>

#include "core/keys.hpp"
#include "game/input.hpp"
#include "game/present.hpp"
#include "game/scene.hpp"
#include "game/sim.hpp"
#include "game/tables/palettes.hpp"
#include "runtime/screens.hpp"

namespace pre2 {

namespace screens_detail {

namespace {

// The palette fades step through the palette entry by entry and wait for a display retrace at
// the start of every group of 32 entries.
constexpr unsigned kFadeEntriesPerRetrace = 32;
constexpr u8 kFadeInStep = 2;               // per component and pass
constexpr u8 kFadeInLimit = 63 - kFadeInStep;   // a component above this does not move
constexpr u8 kFadeOutStep = 4;
// With fades disabled the fade in writes this many entries at once.
constexpr unsigned kInstantFadeEntries = 160;

// The ShowPresentTitle palette morph: 768 components, a retrace after every 82 writes.
constexpr unsigned kMorphComponents = 3 * 256;
constexpr unsigned kMorphWritesPerRetrace = 82;

u8& component(assets::Rgb6& c, unsigned k) { return k == 0 ? c.r : k == 1 ? c.g : c.b; }
u8 component(const assets::Rgb6& c, unsigned k) { return k == 0 ? c.r : k == 1 ? c.g : c.b; }

// The palettes a BIOS mode set loads (c/vga_bios.c dac_cga / dac_ega / dac_vga256). The 6-bit
// intensities 2Ah and 15h are the two levels of the CGA / EGA colours.
constexpr u8 kFull = 0x2A, kHalf = 0x15;

assets::Rgb6 dac_cga(unsigned i) {
    const unsigned bright = (i >> 4) & 1;
    assets::Rgb6 c{static_cast<u8>(((i >> 2) & 1) * kFull + bright * kHalf), static_cast<u8>(((i >> 1) & 1) * kFull + bright * kHalf),
                   static_cast<u8>((i & 1) * kFull + bright * kHalf)};
    if ((i & 0x17) == 0x06) c.g = kHalf;   // brown
    return c;
}
assets::Rgb6 dac_ega(unsigned i) {
    return assets::Rgb6{static_cast<u8>(((i >> 2) & 1) * kFull + ((i >> 5) & 1) * kHalf),
                        static_cast<u8>(((i >> 1) & 1) * kFull + ((i >> 4) & 1) * kHalf),
                        static_cast<u8>((i & 1) * kFull + ((i >> 3) & 1) * kHalf)};
}
// 256 colours: the 16 CGA colours, 16 greys, 216 hue-wheel entries, black. Entries 32..247 follow
// the documented structure (c/vga_bios.c): never visible, the picture fade in zeroes the whole
// palette one retrace after the mode set, while the screen is still colour 0.
assets::Rgb6 dac_vga256(unsigned i) {
    static constexpr u8 kGrey[16] = {0x00, 0x05, 0x08, 0x0B, 0x0E, 0x11, 0x14, 0x18, 0x1C, 0x20, 0x24, 0x28, 0x2D, 0x32, 0x38, 0x3F};
    if (i < 16) return dac_cga(((i & 8) << 1) | (i & 7));
    if (i < 32) return assets::Rgb6{kGrey[i - 16], kGrey[i - 16], kGrey[i - 16]};
    if (i >= 248) return assets::Rgb6{};
    static constexpr u8 kTop[3] = {0x3F, 0x1C, 0x10};
    static constexpr u8 kSat[3][3] = {{0x00, 0x1F, 0x2D}, {0x00, 0x0E, 0x14}, {0x00, 0x08, 0x0B}};
    const unsigned k = i - 32, group = k / 72, block = (k / 24) % 3, h = k % 24;
    const int hi = kTop[group], lo = kSat[group][block];
    const unsigned seg = h / 4, step = h % 4;
    const u8 up = static_cast<u8>(lo + (hi - lo) * static_cast<int>(step) / 4);
    const u8 dn = static_cast<u8>(hi - (hi - lo) * static_cast<int>(step) / 4);
    const u8 h8 = static_cast<u8>(hi), l8 = static_cast<u8>(lo);
    switch (seg) {   // blue -> magenta -> red -> yellow -> green -> cyan
    case 0: return assets::Rgb6{up, l8, h8};
    case 1: return assets::Rgb6{h8, l8, dn};
    case 2: return assets::Rgb6{h8, up, l8};
    case 3: return assets::Rgb6{dn, h8, l8};
    case 4: return assets::Rgb6{l8, h8, up};
    default: return assets::Rgb6{l8, dn, h8};
    }
}

const assets::Picture& picture_of(const Sim& g, ScreenPicture p) {
    const assets::GameAssets& a = g.game_assets();
    switch (p) {
    case ScreenPicture::Titus: return a.titus;
    case ScreenPicture::Present: return a.present.picture;
    case ScreenPicture::Menu: return a.menu;
    case ScreenPicture::Menu2: return a.menu2;
    case ScreenPicture::Castle: return a.castle;
    case ScreenPicture::TheEnd: return a.theend;
    case ScreenPicture::GameOver: return a.game_over;
    case ScreenPicture::Intro: return a.intro;
    case ScreenPicture::None: break;
    }
    return a.menu;   // not reached: every caller names a picture
}

void show_picture(Sim& g, ScreenPicture p) {
    FrontendState& f = g.st.frontend;
    f.display = ScreenScene{};
    f.display.kind = ScreenKind::Picture;
    f.display.picture = p;
    f.transition_kind = 0;
}

void set_fade_transition(Sim& g, TransitionPhase phase, u16 step) {
    FrontendState& f = g.st.frontend;
    f.transition_kind = static_cast<u8>(TransitionKind::PaletteFade);
    f.transition_phase = static_cast<u8>(phase);
    f.transition_step = step;
}

// ---- fade in ------------------------------------------------------------------------------------
//
// Original: fade_in_passes. Passes over the first FadeEntryCount entries: each component below
// its target moves up by 2 (never clamped: assets.md 6.3); the fade ends after a pass that moved
// nothing. Besides the palette, the fade leaves the green and blue it last read behind, and the
// PRESENT title's morph starts its retrace counter from that green.

enum FadePhase : u8 { kFadeIdle = 0, kFadeRunning = 1 };

void begin_fade_in_passes(Sim& g, const std::array<assets::Rgb6, 256>& target) {
    FadeInMachine& m = g.st.frontend.fade_in;
    m.phase = kFadeRunning;
    m.target = target;
    m.last_green = 0;   // none read yet
    m.last_blue = 0;
    m.moved_in_pass = 0;
    m.waited = false;
    m.pass = 0;
    g.st.frontend.fade_entry_index = 0;
    set_fade_transition(g, TransitionPhase::Opening, 0);
}

Pace step_fade_in_passes(Sim& g) {
    FrontendState& f = g.st.frontend;
    FadeInMachine& m = f.fade_in;
    if (m.phase == kFadeIdle) return Pace::Done;
    for (;;) {
        if (f.fade_entry_index % kFadeEntriesPerRetrace == 0 && !m.waited) {
            m.waited = true;
            publish_palette(g);
            return Pace::Retrace;
        }
        m.waited = false;
        if (!g.cfg.fades) {
            // Fades disabled: 160 entries at once, whatever the entry count; nothing read.
            for (unsigned i = 0; i < kInstantFadeEntries; ++i) g.st.video.dac[i] = m.target[i];
            g.out.palette_cut = true;
            m.phase = kFadeIdle;
            f.transition_kind = 0;
            publish_palette(g);
            return Pace::Done;
        }
        const unsigned entry = f.fade_entry_index;
        assets::Rgb6& colour = g.st.video.dac[entry];
        m.last_green = colour.g;   // as read, before the step
        m.last_blue = colour.b;
        const assets::Rgb6 target = m.target[entry];
        for (unsigned c = 0; c < 3; ++c) {
            u8& v = component(colour, c);
            if (component(target, c) > v && v <= kFadeInLimit) {
                v += kFadeInStep;
                ++m.moved_in_pass;
            }
        }
        ++f.fade_entry_index;
        if (f.fade_entry_index < f.fade_entry_count) continue;
        // The end of a pass.
        ++m.pass;
        if (m.moved_in_pass == 0) {
            m.phase = kFadeIdle;
            f.transition_kind = 0;
            publish_palette(g);
            return Pace::Done;
        }
        m.moved_in_pass = 0;
        f.fade_entry_index = 0;
        set_fade_transition(g, TransitionPhase::Opening, m.pass);
    }
}

// Presentation only: the next change of every entry of the retrace-paced fade in progress, by the
// rules of the fades here and of the PRESENT morph, from their current state (they publish at the
// start of every group of 32 entries, i.e. once per retrace; the group at FadeEntryIndex is
// processed at the next retrace and published with it).
std::shared_ptr<const PaletteAhead> fade_ahead(const Sim& g) {
    const FrontendState& f = g.st.frontend;
    const auto& dac = g.st.video.dac;
    enum class Rule { None, In, Out, Morph } rule = Rule::None;
    if (f.fade_in.phase != kFadeIdle) rule = g.cfg.fades ? Rule::In : Rule::None;   // fades off: a snap, a cut
    else if (f.fade_out.phase != kFadeIdle) rule = Rule::Out;
    else if (f.present.phase == 2) rule = Rule::Morph;   // the morph phase of ShowPresentTitle
    if (rule == Rule::None) return nullptr;

    auto ahead = std::make_shared<PaletteAhead>();
    ahead->next = dac;
    bool any = false;
    const auto set = [](assets::Rgb6& c, unsigned k, u8 v) { component(c, k) = v; };
    if (rule == Rule::In || rule == Rule::Out) {
        const unsigned count = f.fade_entry_count;
        const unsigned groups = (count + kFadeEntriesPerRetrace - 1) / kFadeEntriesPerRetrace;
        const unsigned next_group = f.fade_entry_index / kFadeEntriesPerRetrace;
        for (unsigned e = 0; e < count && e < 256; ++e) {
            assets::Rgb6 n = dac[e];
            for (unsigned c = 0; c < 3; ++c) {
                const u8 v = component(dac[e], c);
                if (rule == Rule::In) {
                    if (component(f.fade_in.target[e], c) > v && v <= kFadeInLimit) set(n, c, static_cast<u8>(v + kFadeInStep));
                } else {
                    set(n, c, v > kFadeOutStep ? static_cast<u8>(v - kFadeOutStep) : u8{0});
                }
            }
            if (n.r == dac[e].r && n.g == dac[e].g && n.b == dac[e].b) continue;
            const unsigned group = e / kFadeEntriesPerRetrace;
            ahead->next[e] = n;
            ahead->retraces[e] = static_cast<u16>(group >= next_group ? group - next_group + 1 : groups - next_group + group + 1);
            any = true;
        }
    } else {
        // The morph: 768 components, a write counter that continues across passes; a pass that
        // snapped nothing ends it.
        const PresentMachine& m = f.present;
        const unsigned writes_to_publication = m.writes_since_retrace + 1u >= kMorphWritesPerRetrace ? 1u : kMorphWritesPerRetrace - m.writes_since_retrace;
        const auto step = [&](unsigned k, u8& out) {
            const tables::Rgb6 te = tables::kPresentMorphPalette[k / 3];
            out = component(dac[k / 3], k % 3);
            return step_morph_component(k % 3 == 0 ? te.r : k % 3 == 1 ? te.g : te.b, out);
        };
        bool pass_snaps = m.snapped_in_pass != 0;
        for (unsigned k = m.k; k < kMorphComponents && !pass_snaps; ++k) {
            u8 o;
            pass_snaps = step(k, o);
        }
        // The publication (1 = the next one) and the value of every component that will change.
        std::array<std::array<unsigned, 3>, 256> pub{};
        std::array<std::array<u8, 3>, 256> value{};
        for (unsigned k = 0; k < kMorphComponents; ++k) {
            if (k < m.k && !pass_snaps) continue;   // the morph ends before the next pass
            u8 o;
            step(k, o);
            if (o == component(dac[k / 3], k % 3)) continue;
            const unsigned writes = (k + kMorphComponents - m.k) % kMorphComponents + 1;
            pub[k / 3][k % 3] = writes <= writes_to_publication
                                    ? 1
                                    : 1 + (writes - writes_to_publication + kMorphWritesPerRetrace - 1) / kMorphWritesPerRetrace;
            value[k / 3][k % 3] = o;
        }
        // An entry's next change is the earliest publication that changes any of its components
        // (a group boundary can fall inside an entry); that publication shows the components
        // changed by it only.
        for (unsigned e = 0; e < 256; ++e) {
            unsigned first_pub = 0;
            for (unsigned c = 0; c < 3; ++c)
                if (pub[e][c] != 0 && (first_pub == 0 || pub[e][c] < first_pub)) first_pub = pub[e][c];
            if (first_pub == 0) continue;
            for (unsigned c = 0; c < 3; ++c)
                if (pub[e][c] == first_pub) set(ahead->next[e], c, value[e][c]);
            ahead->retraces[e] = static_cast<u16>(first_pub);
            any = true;
        }
    }
    if (!any) return nullptr;
    return ahead;
}

}  // namespace

bool step_morph_component(u8 target, u8& value) {
    if (target == value) return false;
    // The components are 6-bit, so the 8-bit difference of the original is the plain distance.
    const int distance = target > value ? target - value : value - target;
    if (distance < 2) {
        value = target;
        return true;
    }
    value = static_cast<u8>(target > value ? value + 2 : value - 2);
    return false;
}

void publish_screen(Sim& g) {
    const FrontendState& f = g.st.frontend;
    Scene& s = g.out.scene;
    ++g.out.scene_serial;
    g.out.palette_ahead = fade_ahead(g);
    s.kind = SceneKind::Screen;
    s.screen = f.display;
    s.palette = g.st.video.dac;
    s.blank = f.video_disabled;
    s.transition = Transition{};
    if (f.display.kind == ScreenKind::Ring) {
        s.screen.ring.pixels = std::make_shared<const DisplayRingPixels>(f.ring);
        s.transition.kind = TransitionKind::MapScroll;
        s.transition.centre_x = f.display.ring.scroll_x;
        s.transition.centre_y = f.display.ring.scroll_y;
    }
    if (f.transition_kind != 0) {
        s.transition.kind = static_cast<TransitionKind>(f.transition_kind);
        s.transition.phase = static_cast<TransitionPhase>(f.transition_phase);
        s.transition.step = f.transition_step;
    }
}

void publish_palette(Sim& g) {
    if (g.out.scene.kind == SceneKind::Screen) {
        publish_screen(g);
        return;
    }
    g.out.scene.palette = g.st.video.dac;
    ++g.out.scene_serial;
    g.out.palette_ahead = fade_ahead(g);
}

void set_dac_block_0_15(Sim& g, const tables::Rgb6* block) {
    for (unsigned i = 0; i < 16; ++i) g.st.video.dac[i] = assets::Rgb6{block[i].r, block[i].g, block[i].b};
    g.out.palette_cut = true;
}

void bios_mode_set(Sim& g, VideoMode mode) {
    FrontendState& f = g.st.frontend;
    for (unsigned i = 0; i < 256; ++i) {
        if (mode == VideoMode::Colours256) g.st.video.dac[i] = dac_vga256(i);
        else g.st.video.dac[i] = i < 64 ? dac_ega(i) : assets::Rgb6{};
    }
    g.out.palette_cut = true;
    f.video_disabled = false;   // a mode set turns the video output on
    f.pel_pan = 0;
    f.display = ScreenScene{};
    if (mode == VideoMode::HighRes16) {
        f.display.width = 640;
        f.display.height = 480;
    }
    f.transition_kind = 0;
}

// set_level_video_mode sets the palette, the image records, video on and pel pan 0; the screen
// shows the black page of the 16-colour mode.
void level_video_mode(Sim& g) {
    set_level_video_mode(g);
    FrontendState& f = g.st.frontend;
    f.display = ScreenScene{};
    f.transition_kind = 0;
}

// ---- a full-screen picture with a fade in --------------------------------------------------------

enum PictureFadeInPhase : u8 {
    kPictureIdle = 0,
    kPictureModeSet,     // the mode set is on screen; wait a retrace
    kPictureShown,       // the palette black, the picture drawn; wait a retrace
    kPictureStartFade,
    kPictureFadeIn,
};

void begin_show_mode13_picture_fade_in(Sim& g, u8 entry_count, ScreenPicture picture) {
    FrontendState& f = g.st.frontend;
    f.fade_entry_count = entry_count;
    bios_mode_set(g, VideoMode::Colours256);
    f.mode13.picture = picture;
    f.mode13.fade_last_green = 0;
    f.mode13.phase = kPictureModeSet;
}

Pace step_show_mode13_picture_fade_in(Sim& g) {
    FrontendState& f = g.st.frontend;
    Mode13PictureMachine& m = f.mode13;
    switch (m.phase) {
    case kPictureModeSet:
        publish_screen(g);
        m.phase = kPictureShown;
        return Pace::Retrace;
    case kPictureShown:
        g.st.video.dac.fill(assets::Rgb6{});
        g.out.palette_cut = true;
        show_picture(g, m.picture);
        publish_screen(g);
        m.phase = kPictureStartFade;
        return Pace::Retrace;
    case kPictureStartFade: {
        f.video_disabled = false;
        std::array<assets::Rgb6, 256> target{};
        const assets::Palette& pal = picture_of(g, m.picture).palette;
        std::copy_n(pal.begin(), std::min<std::size_t>(pal.size(), target.size()), target.begin());
        begin_fade_in_passes(g, target);
        m.phase = kPictureFadeIn;
        [[fallthrough]];
    }
    case kPictureFadeIn: {
        const Pace p = step_fade_in_passes(g);
        if (p != Pace::Done) return p;
        const FadeInMachine& fade = f.fade_in;
        m.fade_last_green = fade.last_green;
        m.phase = kPictureIdle;
        return Pace::Done;
    }
    default: return Pace::Done;
    }
}

u8 mode13_picture_last_green(const Sim& g) { return g.st.frontend.mode13.fade_last_green; }

// ---- the MENU2 picture ---------------------------------------------------------------------------

enum PlanarPicturePhase : u8 { kPlanarIdle = 0, kPlanarModeSet, kPlanarShow, kPlanarFadeIn };

void begin_show_planar_picture(Sim& g) {
    level_video_mode(g);
    g.st.frontend.planar.phase = kPlanarModeSet;
}

Pace step_show_planar_picture(Sim& g) {
    FrontendState& f = g.st.frontend;
    PlanarPictureMachine& m = f.planar;
    switch (m.phase) {
    case kPlanarModeSet:
        publish_screen(g);
        m.phase = kPlanarShow;
        return Pace::Retrace;
    case kPlanarShow: {
        // The palette black, the four planes drawn; the fade in toward the picture's 16 colours
        // (the rest of the target is black) over the entry count the last fade left.
        g.st.video.dac.fill(assets::Rgb6{});
        g.out.palette_cut = true;
        show_picture(g, ScreenPicture::Menu2);
        std::array<assets::Rgb6, 256> target{};
        const assets::Palette& pal = g.game_assets().menu2.palette;
        std::copy_n(pal.begin(), std::min<std::size_t>(pal.size(), 16), target.begin());
        begin_fade_in_passes(g, target);
        m.phase = kPlanarFadeIn;
        [[fallthrough]];
    }
    case kPlanarFadeIn: {
        const Pace p = step_fade_in_passes(g);
        if (p != Pace::Done) return p;
        m.phase = kPlanarIdle;
        return Pace::Done;
    }
    default: return Pace::Done;
    }
}

}  // namespace screens_detail

// ---- fade to black -------------------------------------------------------------------------------
//
// Original: FadeOutPaletteToBlack. Passes over the first FadeEntryCount entries, each component
// down by 4 (stopping at 0), until a pass finds every component black. With fades disabled it
// does nothing.

void begin_fade_out_palette_to_black(Sim& g) {
    FrontendState& f = g.st.frontend;
    FadeOutMachine& m = f.fade_out;
    m.phase = screens_detail::kFadeIdle;
    if (!g.cfg.fades) return;
    m.phase = screens_detail::kFadeRunning;
    m.lit_in_pass = 0;
    m.waited = false;
    m.pass = 0;
    f.fade_entry_index = 0;
    screens_detail::set_fade_transition(g, TransitionPhase::Closing, 0);
}

Pace step_fade_out_palette_to_black(Sim& g) {
    using namespace screens_detail;
    FrontendState& f = g.st.frontend;
    FadeOutMachine& m = f.fade_out;
    if (m.phase == kFadeIdle) return Pace::Done;
    for (;;) {
        if (f.fade_entry_index % kFadeEntriesPerRetrace == 0 && !m.waited) {
            m.waited = true;
            publish_palette(g);
            return Pace::Retrace;
        }
        m.waited = false;
        assets::Rgb6& colour = g.st.video.dac[f.fade_entry_index];
        const u8 red = colour.r;
        for (unsigned c = 0; c < 3; ++c) {
            u8& v = component(colour, c);
            v = v > kFadeOutStep ? static_cast<u8>(v - kFadeOutStep) : u8{0};
            // quirk: the test for "still lit" also takes the red as read before the step, so a
            // pass that takes the last red to 0 is followed by one more pass.
            m.lit_in_pass = static_cast<u16>(m.lit_in_pass | (red << 8) | v);
        }
        ++f.fade_entry_index;
        if (f.fade_entry_index < f.fade_entry_count) continue;
        ++m.pass;
        set_fade_transition(g, TransitionPhase::Closing, m.pass);
        if (m.lit_in_pass == 0) {
            m.phase = kFadeIdle;
            publish_palette(g);
            return Pace::Done;
        }
        m.lit_in_pass = 0;
        f.fade_entry_index = 0;
    }
}

// ---- wait for a button press ---------------------------------------------------------------------

namespace {

enum ButtonWaitPhase : u8 { kButtonFirstTurn = 0, kButtonWaitPress, kButtonWaitRelease, kButtonDone };

bool button_down(const Sim& g) {
    return (g.st.input.key_down_table[key_index(Key::F4)] | g.st.input.input_fire) != 0;
}

}  // namespace

void begin_wait_for_button_press_release(Sim& g) { g.st.frontend.button_wait.phase = kButtonFirstTurn; }

// Original: WaitForButtonPressRelease. Two busy loops without a clock (timing.md 7 "Button
// waits"): each iteration is one turn, first until F4 or fire is down, then until both are up.
Pace step_wait_for_button_press_release(Sim& g) {
    ButtonWaitMachine& m = g.st.frontend.button_wait;
    switch (m.phase) {
    case kButtonFirstTurn:
        m.phase = kButtonWaitPress;
        return Pace::Turn;
    case kButtonWaitPress:
        poll_input_state(g);
        if (button_down(g)) m.phase = kButtonWaitRelease;
        return Pace::Turn;
    case kButtonWaitRelease:
        poll_input_state(g);
        if (button_down(g)) return Pace::Turn;
        m.phase = kButtonDone;
        return Pace::Done;
    default: return Pace::Done;
    }
}

}  // namespace pre2
