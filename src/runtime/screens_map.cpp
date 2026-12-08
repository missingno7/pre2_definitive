// The map screens on the 8 KiB display ring: ShowWorldMapScrollIn (cs:9520) and
// RunCallbackMapScreen (cs:96D5) with its callbacks UpdateModeSelectFrame / UpdateCodeEntryFrame,
// AdvanceMapFrame and DrawFontString (cs:9886).
// Sources: pre2_recon c/screens.c; frontend.md 4-6, passwords.md 5-6, timing.md 7 (both loops
// R-paced: WaitNextVerticalRetrace / WaitVerticalRetraceStart).
//
// The ring (game/scene_screens.hpp) is simulated byte for byte: the map screens' pictures are not
// a clean scroll (the world map shows the map one row up and starts black; the MOTIF pattern has
// a black bottom row and seams where the 40-byte pitch meets the 8 KiB wrap; the text's
// unmasked bytes past 1FFFh and its erase at the previous start offset leave their marks), and
// all of that is what the original shows.
#include <string_view>

#include "core/keys.hpp"
#include "game/effects.hpp"
#include "game/input.hpp"
#include "game/scene.hpp"
#include "game/sim.hpp"
#include "game/sound.hpp"
#include "game/tables/frontend.hpp"
#include "game/tables/math.hpp"
#include "game/tables/palettes.hpp"
#include "game/tables/sprites.hpp"
#include "runtime/screens.hpp"

namespace pre2 {

using namespace screens_detail;

namespace {

constexpr u16 kRingMask = 0x1FFF;      // BP = 1FFFh (AdvanceMapFrame's return, the loop relies on it)
constexpr u16 kRowPitch = 0x28;
constexpr u16 kFontStride = 0x1080;    // one pixel-phase font table
constexpr unsigned kFontSource = 0x1FE0;   // ALLFONTS offset of the map font
constexpr unsigned kFontWords = 0x560;

// ---- ring byte operations (a byte address covers 8 pixels; addresses >= 2000h are VRAM the
// display never shows, and nothing reads them back: every VRAM read here is masked) ---------------

void ring_write_plane(DisplayRingPixels& r, u16 addr, unsigned plane, u8 bits) {
    if (addr >= kDisplayRingBytes) return;
    const u8 bit = static_cast<u8>(1u << plane);
    for (unsigned i = 0; i < 8; ++i) {
        u8& px = r[addr * 8u + i];
        px = static_cast<u8>(((bits >> (7 - i)) & 1) ? (px | bit) : (px & ~bit));
    }
}

void ring_clear_planes_2_3(DisplayRingPixels& r, u16 addr) {
    if (addr >= kDisplayRingBytes) return;
    for (unsigned i = 0; i < 8; ++i) r[addr * 8u + i] = static_cast<u8>(r[addr * 8u + i] & 3);
}

// A latch copy of one byte (all four planes; both addresses already masked).
void ring_copy_byte(DisplayRingPixels& r, u16 dst, u16 src) {
    for (unsigned i = 0; i < 8; ++i) r[dst * 8u + i] = r[src * 8u + i];
}

// ---- the map font (RunCallbackMapScreen's shifted tables) ---------------------------------------
//
// Eight tables of 1080h bytes, one per pixel phase s: 560h source words of ALLFONTS from 1FE0h,
// each (first byte = left) shifted right by s into three bytes, then 30h zero words (glyph 2Bh,
// blank). Source bytes past the end of the 10528-byte font read 0 (assets.md 8.3). The tables
// are a pure function of the font, so the byte at table offset `off` is computed when read.
u8 map_font_byte(const std::vector<u8>& raw, u16 off) {
    const unsigned bank = off / kFontStride, r = off % kFontStride;
    if (bank >= 8 || r >= kFontWords * 3) return 0;
    const unsigned w = r / 3, part = r % 3;
    const unsigned a = kFontSource + 2 * w;
    const u32 b0 = a < raw.size() ? raw[a] : 0;
    const u32 b1 = a + 1 < raw.size() ? raw[a + 1] : 0;
    const u32 t = ((b0 << 16) | (b1 << 8)) >> bank;
    return static_cast<u8>(part == 0 ? t >> 16 : part == 1 ? t >> 8 : t);
}

// DrawFontString (cs:9886) over `text` (its end is the NUL terminator).
void draw_font_string(Sim& g, std::string_view text) {
    FrontendState& f = g.st.frontend;
    const std::vector<u8>& raw = g.game_assets().font.raw;
    for (char ch : text) {
        const u8 c = static_cast<u8>(ch);
        u8 al;
        if (c == 0x20) {
            al = 0x2B;                                  // space: glyph 2Bh (blank)
        } else {
            if (c < 0x30) return;                       // terminator ('-' and below)
            al = static_cast<u8>(c - 0x30);
            if (al > 9) al = static_cast<u8>(al - 7);
        }
        u16 si = static_cast<u16>(al * 0x60u + f.text_font_bank + 6);
        const u16 cursor = static_cast<u16>(f.text_cursor_offset + f.text_advance);
        f.text_cursor_offset = cursor;
        u16 di = static_cast<u16>(cursor + 0x50);
        const u16 draw = static_cast<u16>(di + f.screen_start_offset);
        // quirk: the erase uses the previous start offset (frontend.md 4), so with a moved start
        // it clears planes 2-3 of other bytes than those drawn.
        di = static_cast<u16>(di + f.prev_screen_start_offset);
        for (int row = 0; row < 12; ++row) {            // erase: map mask 0Ch, 3 bytes per row
            di &= kRingMask;
            ring_clear_planes_2_3(f.ring, di);
            ring_clear_planes_2_3(f.ring, static_cast<u16>(di + 1));
            ring_clear_planes_2_3(f.ring, static_cast<u16>(di + 2));
            di = static_cast<u16>(di + kRowPitch);
        }
        di = draw;
        for (unsigned plane = 2; plane <= 3; ++plane) {  // map masks 4 and 8
            for (int row = 0; row < 12; ++row) {
                di &= kRingMask;
                ring_write_plane(f.ring, di, plane, map_font_byte(raw, si));
                ring_write_plane(f.ring, static_cast<u16>(di + 1), plane, map_font_byte(raw, static_cast<u16>(si + 1)));
                ring_write_plane(f.ring, static_cast<u16>(di + 2), plane, map_font_byte(raw, static_cast<u16>(si + 2)));
                si = static_cast<u16>(si + 3);
                di = static_cast<u16>(di + kRowPitch);
            }
            si = static_cast<u16>(si + 0x0C);
            di = static_cast<u16>(di - 0x1E0);
        }
    }
}

// The CRTC start of the frame: (MapScrollY * 40 + MapScrollX / 8) & 1FFFh, and the
// ScreenStartOffset / PrevScreenStartOffset pair.
void set_screen_start(FrontendState& f) {
    const u16 ax = static_cast<u16>(kRowPitch * f.map_scroll_y);
    const u16 bx = static_cast<u16>(((f.map_scroll_x >> 3) + ax) & kRingMask);
    f.prev_screen_start_offset = f.screen_start_offset;
    f.screen_start_offset = bx;
}

// The semantic fields of the ring view and the displayed start / pel of the frame.
void sync_ring_view(FrontendState& f) {
    RingView& v = f.display.ring;
    v.scroll_x = static_cast<i16>(f.map_scroll_x);
    v.scroll_y = static_cast<i16>(f.map_scroll_y);
    v.wave_phase = f.wave_phase;
    v.expert_flag = f.expert_flag;
    v.code_box = f.code_box;
    v.code_state = f.code_entry_state;
}

void start_ring_display(FrontendState& f, RingScreen screen) {
    f.display = ScreenScene{};
    f.display.kind = ScreenKind::Ring;
    f.display.ring.screen = screen;
    f.display.ring.start = f.screen_start_offset;
    f.display.ring.pel = f.pel_pan;
    f.transition_kind = 0;
}

// ---- AdvanceMapFrame and the callbacks ----------------------------------------------------------

void advance_map_frame(Sim& g) {
    FrontendState& f = g.st.frontend;
    const u16 old = f.map_scroll_x;
    f.map_scroll_x = static_cast<u16>(old - 4);
    f.prev_map_scroll_x = old;
    f.motif_x = static_cast<u16>((f.motif_x + kMotifPeriodX - 4) % kMotifPeriodX);
    f.wave_phase = static_cast<u8>(f.wave_phase + 1);
    if (g.cfg.cpu_class != 0) {
        const i16 d = static_cast<i16>(static_cast<i16>(tables::kSineTable[f.wave_phase]) >> 4);   // cbw; sar ax,4
        const u16 oldy = f.map_scroll_y;
        f.map_scroll_y = static_cast<u16>(oldy + static_cast<u16>(d));
        f.prev_map_scroll_y = oldy;
        f.motif_y = static_cast<u16>((f.motif_y + kMotifPeriodY + d) % kMotifPeriodY);
    }
    f.text_font_bank = static_cast<u16>((old & 7) * kFontStride);
}

bool space_or_enter(const Sim& g) {
    const auto& t = g.st.input.key_down_table;
    return (t[key_index(Key::Space)] | t[key_index(Key::Enter)]) != 0;
}

// UpdateModeSelectFrame: "MODE" and the choice; the arrows toggle ExpertFlag; Space / Enter
// held requests the exit. Break codes are ignored; other make codes are consumed.
void update_mode_select_frame(Sim& g) {
    FrontendState& f = g.st.frontend;
    advance_map_frame(g);
    f.text_advance = 4;
    f.text_cursor_offset = 0x0C38;
    draw_font_string(g, tables::kTextMode);
    f.text_cursor_offset = 0x1185;
    f.text_advance = 3;
    draw_font_string(g, f.expert_flag == 0 ? tables::kTextBeginner : tables::kTextExpert);
    const u8 bl = g.st.input.last_scan_code;
    if (bl & 0x80) return;
    if (space_or_enter(g)) {
        f.screen_exit_requested = static_cast<u8>(f.screen_exit_requested + 1);
        return;
    }
    g.st.input.last_scan_code = 0;
    if (bl == key_index(Key::Up) || bl == key_index(Key::Left) || bl == key_index(Key::Right) || bl == key_index(Key::Down))
        f.expert_flag = static_cast<u8>(f.expert_flag ^ 1);
}

// loc_9AC8: the boxes reset.
void reset_code_boxes(FrontendState& f) {
    f.code_box = {{'[', '[', '[', '['}};
    f.code_entry_state = 0;
    f.code_input_count = 0;
}

// loc_9A9B: accepted level DX: CurrentLevel = DX mod 10, ExpertFlag = DX >= 10, state 2.
void accept_code(Sim& g, u16 dx) {
    u8 dl = lo8(dx), expert = 0;
    if (dl >= 0x0A) {
        dl = static_cast<u8>(dl - 0x0A);
        expert = 1;
    }
    g.st.game.current_level = dl;
    g.st.frontend.expert_flag = expert;
    g.st.frontend.code_entry_state = 2;
}

// loc_9A27: a complete code: the history hash (passwords.md 6), then ComputePasswordCode(0..12h);
// a miss shifts the history and sets state 1.
void check_code(Sim& g) {
    FrontendState& f = g.st.frontend;
    f.code_error_timer = 0;
    const u16 di = f.code_history0, si = f.code_history1, bp = f.code_history2;
    u16 ax = rol16(di, 2);
    ax = static_cast<u16>(lo8(ax) * hi8(ax));                     // mul ah
    ax ^= si;
    const u32 prod = static_cast<u32>(ax) * bp;                   // mul bp: DX:AX
    ax = static_cast<u16>(prod);
    u16 dx = static_cast<u16>(prod >> 16);
    u16 bx = static_cast<u16>(static_cast<u16>(ax + si) >> 1 | static_cast<u16>(ax + si) << 15);   // ror bx,1
    const u8 bh = hi8(bx);
    const u8 rl = static_cast<u8>((lo8(bx) << 1) | (lo8(bx) >> 7));   // rol bl,1
    bx = make16(static_cast<u8>(rl ^ bh), bh);
    bx ^= bp;
    if (ax == 0x36C8 && bx == 0x8BD1 && dx == 0x8E71) {
        dx = static_cast<u16>(f.code_value - 1);
        if (dx <= 0x13) {
            accept_code(g, dx);
            return;
        }
    }
    for (dx = 0; dx <= 0x12; ++dx) {
        if (compute_password_code(g, dx) == f.code_value) {
            accept_code(g, dx);
            return;
        }
    }
    f.code_history0 = f.code_history1;
    f.code_history1 = f.code_history2;
    f.code_history2 = f.code_value;
    f.code_entry_state = 1;
}

// UpdateCodeEntryFrame: "ENTER CODE", the boxes, then the state: 1 counts 8Ch frames of the
// wrong-code display, 2 (accepted) requests the exit; else a make code is typed (the scan table
// gives '0'..'9', 'A'..'F' or '-', ignored) and Space / Enter held cancels.
void update_code_entry_frame(Sim& g) {
    FrontendState& f = g.st.frontend;
    advance_map_frame(g);
    f.text_advance = 3;
    f.text_cursor_offset = 0x0AF2;
    draw_font_string(g, tables::kTextEnterCode);
    f.text_advance = 4;
    f.text_cursor_offset = 0x12C9;
    const std::array<char, 4> box{{static_cast<char>(f.code_box[0]), static_cast<char>(f.code_box[1]),
                                   static_cast<char>(f.code_box[2]), static_cast<char>(f.code_box[3])}};
    draw_font_string(g, std::string_view(box.data(), box.size()));   // ds:B170, NUL at B174h

    if (f.code_entry_state == 1) {                       // loc_9AB4
        f.code_error_timer = static_cast<u16>(f.code_error_timer + 1);
        if (f.code_error_timer >= 0x8C) reset_code_boxes(f);
        return;
    }
    if (f.code_entry_state == 2) {                       // loc_9AC4
        f.screen_exit_requested = static_cast<u8>(f.screen_exit_requested + 1);
        reset_code_boxes(f);
        return;
    }
    const u8 bl = g.st.input.last_scan_code;
    if (bl & 0x80) return;
    if (space_or_enter(g)) {
        f.screen_exit_requested = static_cast<u8>(f.screen_exit_requested + 1);
        reset_code_boxes(f);
        return;
    }
    g.st.input.last_scan_code = 0;
    const u8 al = static_cast<u8>(tables::kCodeScanCharTable[bl]);
    if (al == '-') return;
    u8 ah = static_cast<u8>(al - 0x30);
    if (ah > 9) ah = static_cast<u8>(ah - 7);
    f.code_value = static_cast<u16>((f.code_value << 4) | (ah & 0x0F));   // shl ah,4 then 4x shl ah / rcl dx
    const u16 cnt = f.code_input_count;
    f.code_box[cnt & 3] = al;                            // CodeInputCount is 0..3 here
    f.code_input_count = static_cast<u16>(cnt + 1);
    if (static_cast<u8>(cnt + 1) < 4) return;
    check_code(g);
}

}  // namespace

// ---- RunCallbackMapScreen -------------------------------------------------------------------------

namespace screens_detail {

void begin_run_callback_map_screen(Sim& g, MapScreenCallback callback) {
    FrontendState& f = g.st.frontend;
    f.frame_callback = callback;
    // The loads below (CODE.TRK, MOTIF.SQZ) outlast the key press that led here (config.hpp).
    if (g.cfg.load_outlasts_key) g.st.input.last_scan_code = static_cast<u8>(g.st.input.last_scan_code | 0x80);
    activate_resource_slot(g, 1);                        // CODE.TRK
    f.video_disabled = true;                             // DisableVideoOutput
    // PageInResource(6): MOTIF.SQZ. Planes 0 and 1 (8000 bytes each) to VRAM 0..1F3Fh; the
    // caller's SetLevelVideoMode has just cleared display memory, so planes 2-3 and the bytes
    // 1F40h..1FFFh are 0.
    const assets::IndexedImage& motif = g.game_assets().motif.image;
    f.ring.fill(0);
    for (unsigned a = 0; a < 8000; ++a) {
        const int x0 = static_cast<int>(a % 40) * 8, y = static_cast<int>(a / 40);
        for (int i = 0; i < 8; ++i) f.ring[a * 8u + static_cast<unsigned>(i)] = static_cast<u8>(motif.at(x0 + i, y) & 3);
    }
    // The font tables are built into the MOTIF segment (map_font_byte computes them).
    f.map_scroll_x = 0;
    f.map_scroll_y = 0;
    f.motif_x = 0;
    f.motif_y = 0;
    f.prev_map_scroll_x = 0;
    f.prev_map_scroll_y = 0;
    f.code_input_count = 0;
    f.screen_exit_requested = 0;
    f.code_entry_state = 0;
    f.text_advance = 4;
    f.wave_phase = 2;
    f.screen_first_frame = 1;
    set_dac_block_0_15(g, tables::kMapScreenPalette.data());   // ds:B118
    start_ring_display(f, callback == MapScreenCallback::ModeSelect ? RingScreen::ModeSelect : RingScreen::CodeEntry);
    f.map_screen.phase = 1;
}

Pace step_run_callback_map_screen(Sim& g) {
    FrontendState& f = g.st.frontend;
    MapScreenMachine& m = f.map_screen;
    for (;;) {
        switch (m.phase) {
        case 1:
            // loc_97A8: CRTC start, then WaitVerticalRetraceStart.
            set_screen_start(f);
            sync_ring_view(f);
            publish_screen(g);
            m.phase = 2;
            return Pace::Retrace;
        case 2: {
            const u8 first = f.screen_first_frame;
            f.screen_first_frame = 0;
            if (first == 0) {
                // Attribute index 33h (PAS set: this write also ends DisableVideoOutput), pel pan.
                f.pel_pan = static_cast<u8>(f.map_scroll_x & 7);
                f.video_disabled = false;
            }
            f.display.ring.start = f.screen_start_offset;
            f.display.ring.pel = f.pel_pan;
            f.display.ring.motif_x = f.motif_x;   // of the scroll this start and pel were made from
            f.display.ring.motif_y = f.motif_y;
            if (f.frame_callback == MapScreenCallback::ModeSelect) update_mode_select_frame(g);
            else update_code_entry_frame(g);
            // SetLatchCopyMode: a byte column when bit 3 of MapScrollX changed (VRAM -> VRAM).
            if ((f.prev_map_scroll_x & 8) != (f.map_scroll_x & 8)) {
                u16 si = static_cast<u16>(f.screen_start_offset + 0x27);
                u16 di = static_cast<u16>(si - 0x28);
                for (int cx = 0; cx < 0xC8; ++cx) {
                    si &= kRingMask;
                    di &= kRingMask;
                    ring_copy_byte(f.ring, di, si);
                    si = static_cast<u16>(si + kRowPitch);
                    di = static_cast<u16>(di + kRowPitch);
                }
            }
            // The rows of the wave: 41 bytes per row of (MapScrollY - PrevMapScrollY).
            u16 dx = static_cast<u16>(f.map_scroll_y - f.prev_map_scroll_y);
            if (dx != 0) {
                u16 si, di;
                if (!(dx & 0x8000)) {
                    si = static_cast<u16>(f.screen_start_offset - 1);
                    di = static_cast<u16>(si + 0x1F18);
                } else {
                    dx = static_cast<u16>(-dx);
                    si = static_cast<u16>(f.screen_start_offset - 1);
                    si = static_cast<u16>(si - kRowPitch * lo8(dx));
                    di = si;
                    si = static_cast<u16>(si + 0x1F18);
                }
                u16 cnt = static_cast<u16>(0x29 * lo8(dx));   // LOOP: CX = 0 runs 65536 times
                do {
                    si &= kRingMask;
                    di &= kRingMask;
                    ring_copy_byte(f.ring, di, si);
                    si = static_cast<u16>(si + 1);
                    di = static_cast<u16>(di + 1);
                } while (--cnt != 0);
            }
            if (f.screen_exit_requested == 0) {
                m.phase = 1;
                continue;
            }
            // loc_9881.
            sync_ring_view(f);
            begin_fade_out_palette_to_black(g);
            m.phase = 3;
            [[fallthrough]];
        }
        case 3: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            m.phase = 0;
            return Pace::Done;
        }
        default: return Pace::Done;
        }
    }
}

}  // namespace screens_detail

// ---- ShowWorldMapScrollIn -----------------------------------------------------------------------

namespace {

// The column (map byte column `col`, all four planes, 200 rows) copied into the ring. The map
// buffer holds MAP.SQZ with the stage marker stamped (AND the inverted mask, OR the planes).
void copy_world_map_column(Sim& g, u16 col) {
    FrontendState& f = g.st.frontend;
    const WorldMapMachine& m = f.world_map;
    const assets::IndexedImage& map = g.game_assets().world_map.image;
    const assets::SpriteFrame& marker = g.game_assets().sprites[tables::kMapMarkerFrame];
    const int stamp_w = (marker.width >> 3) * 8;   // width >> 3 bytes (MapMarkerFrameSize low byte)
    const int stamp_h = marker.height;
    u16 di = col;
    for (int row = 0; row < 0xC8; ++row) {
        di &= kRingMask;
        for (int i = 0; i < 8; ++i) {
            const int x = col * 8 + i;
            u8 c = map.at(x, row);
            const int mx = x - m.marker_x, my = row - m.marker_y;
            if (mx >= 0 && mx < stamp_w && my >= 0 && my < stamp_h) {
                const u8 s = marker.pixels[static_cast<std::size_t>(my) * marker.width + static_cast<std::size_t>(mx)];
                if (s != 0) c = s;   // mask = OR of the planes: a non-zero pixel replaces the map's
            }
            f.ring[di * 8u + static_cast<unsigned>(i)] = c;
        }
        di = static_cast<u16>(di + kRowPitch);
    }
}

}  // namespace

void begin_show_world_map_scroll_in(Sim& g) {
    FrontendState& f = g.st.frontend;
    WorldMapMachine& m = f.world_map;
    f.video_disabled = true;                             // DisableVideoOutput
    activate_resource_slot(g, 2);
    // PageInResource(5): MAP.SQZ; the stage marker (frame 457) is stamped into the buffer at
    // byte column x >> 3, row (y - 20h) & FFh (MapNodeTable). Every node keeps the 5x34-byte
    // stamp inside the 80x200 map, so the stamp is a rectangle of the map picture.
    const tables::MapNode node = tables::kMapNodes[g.st.game.current_level];
    m.marker_level = g.st.game.current_level;
    m.marker_x = static_cast<i16>((node.x >> 3) * 8);
    m.marker_y = static_cast<i16>(static_cast<u8>(node.y - 0x20));
    f.map_scroll_y = 0;
    f.prev_map_scroll_x = 0;
    f.prev_map_scroll_y = 0;
    f.map_scroll_x = 8;
    set_dac_block_0_15(g, tables::kWorldMapPalette.data());   // ds:B0E8
    f.video_disabled = false;                            // EnableVideoOutput
    // The play flow calls SetLevelVideoMode right before (LevelRestart): display memory is
    // clear, so the ring starts black.
    f.ring.fill(0);
    start_ring_display(f, RingScreen::WorldMap);
    f.display.ring.marker_level = m.marker_level;
    f.display.ring.marker_x = m.marker_x;
    f.display.ring.marker_y = m.marker_y;
    f.display.ring.marker_frame = tables::kMapMarkerFrame;
    m.phase = 1;
}

Pace step_show_world_map_scroll_in(Sim& g) {
    FrontendState& f = g.st.frontend;
    WorldMapMachine& m = f.world_map;
    for (;;) {
        switch (m.phase) {
        case 1:
            // loc_9613: CRTC start, PollInputState, WaitNextVerticalRetrace.
            set_screen_start(f);
            poll_input_state(g);
            sync_ring_view(f);
            publish_screen(g);
            m.phase = 2;
            return Pace::Retrace;
        case 2: {
            f.pel_pan = static_cast<u8>(f.map_scroll_x & 7);   // attribute 33h: pel pan
            f.video_disabled = false;
            f.display.ring.start = f.screen_start_offset;
            f.display.ring.pel = f.pel_pan;
            const u16 dx = f.map_scroll_x;
            f.map_scroll_x = static_cast<u16>(dx + 1);
            if ((dx & 7) == 0) copy_world_map_column(g, static_cast<u16>((dx >> 3) - 1));
            if (g.st.input.input_fire != 0) {
                m.phase = 5;
                begin_fade_out_palette_to_black(g);
                break;
            }
            if (f.map_scroll_x >= 0x280) {
                m.hold = 0x46;                            // loc_96AE: up to 70 retraces
                m.phase = 3;
                break;
            }
            m.phase = 1;
            break;
        }
        case 3:
            sync_ring_view(f);
            publish_screen(g);
            m.phase = 4;
            return Pace::Retrace;                         // WaitNextVerticalRetrace
        case 4:
            poll_input_state(g);
            m.hold = static_cast<u8>(m.hold - 1);
            if (g.st.input.input_fire != 0 || m.hold == 0) {
                m.phase = 5;
                begin_fade_out_palette_to_black(g);
                break;
            }
            m.phase = 3;
            break;
        case 5: {
            // loc_96C1.
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            g.st.input.last_scan_code = 0;
            g.st.per_life.end_signal = 0;
            m.phase = 0;
            return Pace::Done;
        }
        default: return Pace::Done;
        }
    }
}

}  // namespace pre2
