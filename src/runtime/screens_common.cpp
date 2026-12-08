// Shared parts of the screens: publication, the BIOS mode sets the screens make, the palette fades
// (FadeOutPaletteToBlack, fade_in_passes), ShowMode13PictureFadeIn, ShowPlanarPicture and
// WaitForButtonPressRelease.
// Sources: pre2_recon c/screens.c (ShowMode13PictureFadeIn, fade_in_passes, ShowPlanarPicture,
// FadeOutPaletteToBlack), c/system.c (WaitForButtonPressRelease), c/vga_bios.c (mode-set DAC),
// c/render.c (EnableVideoOutput / DisableVideoOutput); frontend.md 2.5, assets.md 6.3-6.5,
// timing.md 7.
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

// OptionVByte (cs:0007): 5 after CheckVgaAdapter found a VGA. The VGA is a platform fact of this
// program (ProbeVideoMemory succeeds natively), so the value is the constant 5.
constexpr u8 kOptionVByte = 5;

// The DAC component c (0 red, 1 green, 2 blue) of entry i.
u8& dac_component(Sim& g, unsigned i, unsigned c) {
    assets::Rgb6& e = g.st.video.dac[i];
    return c == 0 ? e.r : c == 1 ? e.g : e.b;
}

// c/vga_bios.c dac_cga / dac_ega / dac_vga256: the DAC a BIOS mode set loads.
assets::Rgb6 dac_cga(unsigned i) {
    const unsigned hi = (i >> 4) & 1;
    assets::Rgb6 c{static_cast<u8>(((i >> 2) & 1) * 0x2A + hi * 0x15), static_cast<u8>(((i >> 1) & 1) * 0x2A + hi * 0x15),
                   static_cast<u8>((i & 1) * 0x2A + hi * 0x15)};
    if ((i & 0x17) == 0x06) c.g = 0x15;   // brown
    return c;
}
assets::Rgb6 dac_ega(unsigned i) {
    return assets::Rgb6{static_cast<u8>(((i >> 2) & 1) * 0x2A + ((i >> 5) & 1) * 0x15),
                        static_cast<u8>(((i >> 1) & 1) * 0x2A + ((i >> 4) & 1) * 0x15),
                        static_cast<u8>((i & 1) * 0x2A + ((i >> 3) & 1) * 0x15)};
}
// Mode 13h: the 16 CGA colours, 16 greys, 216 hue-wheel entries, black. Entries 32..247 follow
// the documented structure (c/vga_bios.c): never visible, ShowMode13PictureFadeIn zeroes the
// whole DAC one retrace after the mode set, while the screen is still colour 0.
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

// fade_in_passes (loc_91CF) over `target`, BX = bx in.
void begin_fade_in_passes(Sim& g, const std::array<assets::Rgb6, 256>& target, u16 bx) {
    FadeInMachine& m = g.st.frontend.fade_in;
    m.phase = 1;
    m.target = target;
    m.bl = lo8(bx);
    m.bh = hi8(bx);
    m.bp = 0;
    m.waited = false;
    m.pass = 0;
    g.st.frontend.fade_entry_index = 0;
    set_fade_transition(g, TransitionPhase::Opening, 0);
}

Pace step_fade_in_passes(Sim& g) {
    FrontendState& f = g.st.frontend;
    FadeInMachine& m = f.fade_in;
    if (m.phase == 0) return Pace::Done;
    for (;;) {
        // loc_91D9: one entry; a retrace wait at the start of every 32 entries (entry 0 included).
        if ((f.fade_entry_index & 0x1F) == 0 && !m.waited) {
            m.waited = true;
            publish_palette(g);
            return Pace::Retrace;
        }
        m.waited = false;
        if (!g.cfg.fades) {
            // loc_925E: OptionBits bit 0 clear: 1E0h bytes (160 entries) written at once; BX as
            // it came in. FadeEntryCount is ignored.
            for (unsigned i = 0; i < 160; ++i) g.st.video.dac[i] = m.target[i];
            m.phase = 0;
            f.transition_kind = 0;
            publish_palette(g);
            return Pace::Done;
        }
        const unsigned idx = f.fade_entry_index;
        m.bl = g.st.video.dac[idx].g;   // BL, BH: green and blue as read (before the step)
        m.bh = g.st.video.dac[idx].b;
        const assets::Rgb6 t = m.target[idx];
        const u8 tc[3] = {t.r, t.g, t.b};
        for (unsigned c = 0; c < 3; ++c) {
            u8& v = dac_component(g, idx, c);
            if (tc[c] > v && v <= 0x3D) {   // +2 toward the target, never clamped (assets.md 6.3)
                v = static_cast<u8>(v + 2);
                ++m.bp;
            }
        }
        f.fade_entry_index = static_cast<u8>(f.fade_entry_index + 1);
        if (f.fade_entry_index < f.fade_entry_count) continue;
        // End of a pass.
        ++m.pass;
        if (m.bp == 0) {
            m.phase = 0;
            f.transition_kind = 0;
            publish_palette(g);
            return Pace::Done;
        }
        m.bp = 0;
        f.fade_entry_index = 0;
        set_fade_transition(g, TransitionPhase::Opening, m.pass);
    }
}

u16 fade_in_result(const Sim& g) {
    const FadeInMachine& m = g.st.frontend.fade_in;
    return make16(m.bl, m.bh);
}

}  // namespace

void publish_screen(Sim& g) {
    const FrontendState& f = g.st.frontend;
    Scene& s = g.out.scene;
    ++g.out.scene_serial;
    s.kind = SceneKind::Screen;
    s.screen = f.display;
    s.palette = g.st.video.dac;
    s.blank = f.video_disabled;
    s.transition = Transition{};
    if (f.display.kind == ScreenKind::Ring) {
        s.screen.ring.pixels = std::make_shared<const DisplayRingPixels>(f.ring);
        s.transition.kind = TransitionKind::MapScroll;
        s.transition.centre_x = static_cast<i16>(f.display.ring.scroll_x);
        s.transition.centre_y = static_cast<i16>(f.display.ring.scroll_y);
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
}

void set_dac_block_0_15(Sim& g, const tables::Rgb6* block) {
    for (unsigned i = 0; i < 16; ++i) g.st.video.dac[i] = assets::Rgb6{block[i].r, block[i].g, block[i].b};
}

void bios_mode_set(Sim& g, u8 mode) {
    FrontendState& f = g.st.frontend;
    for (unsigned i = 0; i < 256; ++i) {
        if (mode == 0x13) g.st.video.dac[i] = dac_vga256(i);
        else if (mode == 0x0D) g.st.video.dac[i] = i < 64 ? dac_cga(i) : assets::Rgb6{};
        else g.st.video.dac[i] = i < 64 ? dac_ega(i) : assets::Rgb6{};
    }
    f.video_disabled = false;   // the mode set programs the attribute controller with PAS set
    f.pel_pan = 0;
    f.display = ScreenScene{};
    if (mode == 0x12) {
        f.display.width = 640;
        f.display.height = 480;
    }
    f.transition_kind = 0;
}

void set_slot_frame(Sim& g, unsigned slot, u16 frame) {
    u16& w = g.st.slots.header(slot).frame;
    if ((w == 0xFFFF) != (frame == 0xFFFF)) bump_slot_generation(g, slot);
    w = frame;
}

// set_level_video_mode sets the DAC, the image records, video on and pel pan 0; the screen
// display record becomes the Black page mode 0Dh shows.
void level_video_mode(Sim& g) {
    set_level_video_mode(g);
    FrontendState& f = g.st.frontend;
    f.display = ScreenScene{};
    f.transition_kind = 0;
}

// ---- ShowMode13PictureFadeIn -------------------------------------------------------------------

void begin_show_mode13_picture_fade_in(Sim& g, u8 count, ScreenPicture picture, u16 bx) {
    FrontendState& f = g.st.frontend;
    f.fade_entry_count = count;
    bios_mode_set(g, 0x13);
    f.mode13.picture = picture;
    f.mode13.bx = bx;
    f.mode13.phase = 1;
}

Pace step_show_mode13_picture_fade_in(Sim& g) {
    FrontendState& f = g.st.frontend;
    Mode13PictureMachine& m = f.mode13;
    switch (m.phase) {
    case 1:
        // WaitVerticalRetrace after the mode set (the screen: cleared memory, BIOS DAC).
        publish_screen(g);
        m.phase = 2;
        return Pace::Retrace;
    case 2: {
        // DAC all zero, then the 64000-byte picture (SetPictureCopyPointers); WaitVerticalRetrace.
        g.st.video.dac.fill(assets::Rgb6{});
        show_picture(g, m.picture);
        publish_screen(g);
        m.phase = 3;
        return Pace::Retrace;
    }
    case 3: {
        f.video_disabled = false;   // EnableVideoOutput
        std::array<assets::Rgb6, 256> target{};
        const assets::Palette& pal = picture_of(g, m.picture).palette;
        std::copy_n(pal.begin(), std::min<std::size_t>(pal.size(), target.size()), target.begin());
        begin_fade_in_passes(g, target, m.bx);
        m.phase = 4;
        [[fallthrough]];
    }
    case 4: {
        const Pace p = step_fade_in_passes(g);
        if (p != Pace::Done) return p;
        m.bx = fade_in_result(g);
        m.phase = 0;
        return Pace::Done;
    }
    default: return Pace::Done;
    }
}

u16 mode13_picture_result(const Sim& g) { return g.st.frontend.mode13.bx; }

// ---- ShowPlanarPicture (MENU2) --------------------------------------------------------------------

void begin_show_planar_picture(Sim& g) {
    level_video_mode(g);
    g.st.frontend.planar.phase = 1;
}

Pace step_show_planar_picture(Sim& g) {
    FrontendState& f = g.st.frontend;
    PlanarPictureMachine& m = f.planar;
    switch (m.phase) {
    case 1:
        // WaitVerticalRetrace after SetLevelVideoMode.
        publish_screen(g);
        m.phase = 2;
        return Pace::Retrace;
    case 2: {
        // DAC all zero; four planes of 8000 bytes; the palette at offset 7D00h is the target,
        // 7D30h..7FFFh zeroed (entries 16..255 of the target are 0); fade_in_passes with BX = 0
        // and the stale FadeEntryCount.
        g.st.video.dac.fill(assets::Rgb6{});
        show_picture(g, ScreenPicture::Menu2);
        std::array<assets::Rgb6, 256> target{};
        const assets::Palette& pal = g.game_assets().menu2.palette;
        std::copy_n(pal.begin(), std::min<std::size_t>(pal.size(), 16), target.begin());
        begin_fade_in_passes(g, target, 0);
        m.phase = 3;
        [[fallthrough]];
    }
    case 3: {
        const Pace p = step_fade_in_passes(g);
        if (p != Pace::Done) return p;
        m.phase = 0;
        return Pace::Done;
    }
    default: return Pace::Done;
    }
}

}  // namespace screens_detail

// ---- FadeOutPaletteToBlack ---------------------------------------------------------------------

void begin_fade_out_palette_to_black(Sim& g) {
    FrontendState& f = g.st.frontend;
    FadeOutMachine& m = f.fade_out;
    m.phase = 0;
    if (!g.cfg.fades) return;                                  // OptionBits bit 0 clear
    if (screens_detail::kOptionVByte != 5) return;
    m.phase = 1;
    m.bp = 0;
    m.waited = false;
    m.pass = 0;
    f.fade_entry_index = 0;
    screens_detail::set_fade_transition(g, TransitionPhase::Closing, 0);
}

Pace step_fade_out_palette_to_black(Sim& g) {
    FrontendState& f = g.st.frontend;
    FadeOutMachine& m = f.fade_out;
    if (m.phase == 0) return Pace::Done;
    for (;;) {
        if ((f.fade_entry_index & 0x1F) == 0 && !m.waited) {
            m.waited = true;
            screens_detail::publish_palette(g);
            return Pace::Retrace;
        }
        m.waited = false;
        const unsigned idx = f.fade_entry_index;
        const u8 red = g.st.video.dac[idx].r;
        for (unsigned c = 0; c < 3; ++c) {
            u8& v = screens_detail::dac_component(g, idx, c);
            const u8 res = v > 4 ? static_cast<u8>(v - 4) : u8{0};
            m.bp = static_cast<u16>(m.bp | static_cast<u16>(red << 8) | res);   // quirk: the red read is ORed in
            v = res;
        }
        f.fade_entry_index = static_cast<u8>(f.fade_entry_index + 1);
        if (f.fade_entry_index < f.fade_entry_count) continue;
        ++m.pass;
        screens_detail::set_fade_transition(g, TransitionPhase::Closing, m.pass);
        if (m.bp == 0) {
            m.phase = 0;
            screens_detail::publish_palette(g);
            return Pace::Done;
        }
        m.bp = 0;
        f.fade_entry_index = 0;
    }
}

// ---- WaitForButtonPressRelease -----------------------------------------------------------------

namespace {
bool button_down(const Sim& g) {
    return (g.st.input.key_down_table[key_index(Key::F4)] | g.st.input.input_fire) != 0;
}
}  // namespace

void begin_wait_for_button_press_release(Sim& g) { g.st.frontend.button_wait.phase = 0; }

// Two unpaced busy loops (timing.md 7 "Button waits"): each iteration is one turn (the host pump
// before PollInputState), first until F4 or fire, then until both are up.
Pace step_wait_for_button_press_release(Sim& g) {
    ButtonWaitMachine& m = g.st.frontend.button_wait;
    switch (m.phase) {
    case 0:
        m.phase = 1;
        return Pace::Turn;
    case 1:
        poll_input_state(g);
        if (button_down(g)) m.phase = 2;
        return Pace::Turn;
    case 2:
        poll_input_state(g);
        if (button_down(g)) return Pace::Turn;
        m.phase = 3;
        return Pace::Done;
    default: return Pace::Done;
    }
}

}  // namespace pre2
