// The world map, MODE and ENTER CODE screens.
#include "core/keys.hpp"
#include "game/effects.hpp"
#include "game/input.hpp"
#include "game/present.hpp"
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

constexpr u8 kKeyReleasedBit = 0x80;
constexpr u8 kMusicFrontEndScreens = 1;
constexpr u8 kMusicWorldMap = 2;

void start_scroll_screen(FrontendState& f, ScrollScreen screen) {
    f.display = ScreenScene{};
    f.display.kind = ScreenKind::Scroll;
    f.display.scroll.screen = screen;
    f.transition_kind = 0;
}

void show_motif_frame(Sim& g) {
    FrontendState& f = g.st.frontend;
    ScrollView& view = f.display.scroll;
    view.x = f.map_scroll_x;
    view.y = f.map_scroll_y;
    view.caption_visible = true;
    view.caption_expert = f.expert_flag != 0;
    view.caption_boxes = f.code_box;

    f.map_scroll_x -= 4;
    ++f.wave_phase;
    if (g.cfg.cpu_class != 0) f.map_scroll_y += tables::kSineTable[f.wave_phase] >> 4;
    view.bottom = MotifBottom::Repeat;
    if (g.cfg.cpu_class == 0 || f.map_scroll_x >= -32) {
        view.bottom = MotifBottom::OriginalRow;
    } else if (f.wave_phase >= 118 && f.wave_phase <= 128) {
        // The bottom row slips out of phase while the wave rests at its crest.
        view.bottom = MotifBottom::WaveCrest;
        const i32 crest = view.x + (f.wave_phase - 118) * 4;
        view.crest_x = static_cast<i16>((crest - 4) % kMotifPeriodX);
    }
}

bool space_or_enter(const Sim& g) {
    const auto& down = g.st.input.key_down_table;
    return (down[key_index(Key::Space)] | down[key_index(Key::Enter)]) != 0;
}

// Original: UpdateModeSelectFrame. "MODE" and BEGINNER / EXPERT; an arrow key toggles the
// difficulty, Space / Enter held leaves the screen. Key releases are ignored; any other key press
// is consumed.
void update_mode_select_frame(Sim& g) {
    FrontendState& f = g.st.frontend;
    const u8 key = g.st.input.last_scan_code;
    if (key & kKeyReleasedBit) return;
    if (space_or_enter(g)) {
        ++f.screen_exit_requested;
        return;
    }
    g.st.input.last_scan_code = 0;
    if (key == key_index(Key::Up) || key == key_index(Key::Left) || key == key_index(Key::Right) || key == key_index(Key::Down))
        f.expert_flag ^= 1;
}

// ---- the level code ----------------------------------------------------------------------------

enum CodeEntryState : u8 { kCodeTyping = 0, kCodeWrong = 1, kCodeDone = 2 };

constexpr u16 kWrongCodeFrames = 140;     // the wrong code stays on screen this long (2 s)
constexpr unsigned kLevelsPerMode = 10;   // codes 0..9 are beginner levels, 10..19 expert

// The four boxes empty again.
void reset_code_boxes(FrontendState& f) {
    f.code_box = {{'[', '[', '[', '['}};
    f.code_entry_state = kCodeTyping;
    f.code_input_count = 0;
}

// A code accepted for code index `index` (0..19): the level and the difficulty it starts.
void accept_code(Sim& g, unsigned index) {
    const bool expert = index >= kLevelsPerMode;
    g.st.game.current_level = static_cast<u8>(expert ? index - kLevelsPerMode : index);
    g.st.frontend.expert_flag = expert ? 1 : 0;
    g.st.frontend.code_entry_state = kCodeDone;
}

constexpr u16 rotate_right16(u16 v) { return static_cast<u16>((v >> 1) | (v << 15)); }
constexpr u8 rotate_left8(u8 v) { return static_cast<u8>((v << 1) | (v >> 7)); }

// The hidden cheat (passwords.md 6): the last three wrong codes hash to a fixed triple (they were
// DEAD or ADDE, C0DE, F00D); the next code is then a code index + 1 instead of a level code.
bool cheat_history_matches(const FrontendState& f) {
    const u16 oldest = f.code_history0, middle = f.code_history1, latest = f.code_history2;
    const u16 r = rol16(oldest, 2);
    const u16 bytes_product = static_cast<u16>((r & 0xFF) * (r >> 8));
    const u32 product = static_cast<u32>(bytes_product ^ middle) * latest;
    const u16 product_low = static_cast<u16>(product), product_high = static_cast<u16>(product >> 16);
    const u16 mixed = rotate_right16(static_cast<u16>(product_low + middle));
    const u8 mixed_high = static_cast<u8>(mixed >> 8);
    const u8 mixed_low = static_cast<u8>(rotate_left8(static_cast<u8>(mixed)) ^ mixed_high);
    const u16 check = static_cast<u16>(((mixed_high << 8) | mixed_low) ^ latest);
    return product_low == 0x36C8 && check == 0x8BD1 && product_high == 0x8E71;
}

// Four digits typed: the cheat, then the level codes of this machine (indexes 0..18; expert
// level 9 has no code); a wrong code goes into the history and is shown for a while.
void check_code(Sim& g) {
    FrontendState& f = g.st.frontend;
    f.code_error_timer = 0;
    if (cheat_history_matches(f)) {
        const u16 cheat_index = static_cast<u16>(f.code_value - 1);   // 0000 wraps past the range
        if (cheat_index < 2 * kLevelsPerMode) {
            accept_code(g, cheat_index);
            return;
        }
    }
    for (u16 index = 0; index < 2 * kLevelsPerMode - 1; ++index) {
        if (compute_password_code(g, index) == f.code_value) {
            accept_code(g, index);
            return;
        }
    }
    f.code_history0 = f.code_history1;
    f.code_history1 = f.code_history2;
    f.code_history2 = f.code_value;
    f.code_entry_state = kCodeWrong;
}

// The value of a hexadecimal digit character ('0'..'9', 'A'..'F').
unsigned hex_digit_value(u8 digit) {
    const unsigned v = digit - '0';
    return v > 9 ? v - 7 : v;
}

// Original: UpdateCodeEntryFrame. "ENTER CODE" and the four boxes. A wrong code stays for 140
// frames; an accepted code leaves the screen. Otherwise a key press types a digit (the scan
// table gives '0'..'9', 'A'..'F', or '-' for any other key, which is ignored) and Space / Enter
// held cancels.
void update_code_entry_frame(Sim& g) {
    FrontendState& f = g.st.frontend;
    if (f.code_entry_state == kCodeWrong) {
        ++f.code_error_timer;
        if (f.code_error_timer >= kWrongCodeFrames) reset_code_boxes(f);
        return;
    }
    if (f.code_entry_state == kCodeDone) {
        ++f.screen_exit_requested;
        reset_code_boxes(f);
        return;
    }
    const u8 key = g.st.input.last_scan_code;
    if (key & kKeyReleasedBit) return;
    if (space_or_enter(g)) {
        ++f.screen_exit_requested;
        reset_code_boxes(f);
        return;
    }
    g.st.input.last_scan_code = 0;
    const u8 digit = static_cast<u8>(tables::kCodeScanCharTable[key]);
    if (digit == '-') return;
    // The code is the last four digits typed, as a 16-bit number.
    f.code_value = static_cast<u16>((f.code_value << 4) | hex_digit_value(digit));
    f.code_box[f.code_input_count & 3] = digit;   // the count is 0..3 while typing
    ++f.code_input_count;
    if (f.code_input_count < 4) return;
    check_code(g);
}

// ---- MODE / ENTER CODE screen loop -------------------------------------------------------------


}  // namespace

namespace screens_detail {

// Original: RunCallbackMapScreen, up to its first frame.
void begin_run_callback_map_screen(Sim& g, MapScreenCallback callback) {
    FrontendState& f = g.st.frontend;
    f.frame_callback = callback;
    // Mark the opening key as consumed in the menu's scan byte. Physical key state still
    // changes only when the player presses or releases a key.
    if (g.cfg.consume_map_opening_key) g.st.input.last_scan_code |= kKeyReleasedBit;
    activate_resource_slot(g, kMusicFrontEndScreens);
    g.st.video.display_blanked = true;
    f.map_scroll_x = 0;
    f.map_scroll_y = 0;
    f.code_input_count = 0;
    f.screen_exit_requested = 0;
    f.code_entry_state = kCodeTyping;
    f.wave_phase = 2;
    f.screen_first_frame = 1;
    set_dac_block_0_15(g, tables::kMapScreenPalette);
    start_scroll_screen(f, callback == MapScreenCallback::ModeSelect ? ScrollScreen::ModeSelect : ScrollScreen::CodeEntry);
    f.display.scroll.bottom = MotifBottom::OriginalRow;
    f.display.scroll.code_box = f.code_box;
    f.map_screen.phase = MapScreenPhase::ShowFrame;
}

Pace step_run_callback_map_screen(Sim& g) {
    FrontendState& f = g.st.frontend;
    MapScreenMachine& m = f.map_screen;
    for (;;) {
        switch (m.phase) {
        case MapScreenPhase::ShowFrame:
            publish_screen(g);
            m.phase = MapScreenPhase::NextFrame;
            return Pace::Retrace;
        case MapScreenPhase::NextFrame: {
            if (!f.screen_first_frame) g.st.video.display_blanked = false;
            f.screen_first_frame = 0;
            show_motif_frame(g);
            if (f.frame_callback == MapScreenCallback::ModeSelect) update_mode_select_frame(g);
            else update_code_entry_frame(g);
            f.display.scroll.code_box = f.code_box;
            f.display.scroll.code_state = f.code_entry_state;
            if (f.screen_exit_requested == 0) {
                m.phase = MapScreenPhase::ShowFrame;
                continue;
            }
            begin_fade_out_palette_to_black(g);
            m.phase = MapScreenPhase::FadeOut;
            [[fallthrough]];
        }
        case MapScreenPhase::FadeOut: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            m.phase = MapScreenPhase::Idle;
            return Pace::Done;
        }
        default: return Pace::Done;
        }
    }
}

}  // namespace screens_detail

// ---- the world map -----------------------------------------------------------------------------

namespace {


constexpr u16 kWorldMapScrollStart = 8;
constexpr u16 kWorldMapScrollEnd = 640;   // the map's width
constexpr u8 kWorldMapHoldRetraces = 70;  // about one second, cut short by fire

}  // namespace

// Original: ShowWorldMapScrollIn, up to its first frame. The stage marker of the current level is
// stamped into the map, which then scrolls in from the right.
void begin_show_world_map_scroll_in(Sim& g) {
    FrontendState& f = g.st.frontend;
    WorldMapMachine& m = f.world_map;
    g.st.video.display_blanked = true;
    activate_resource_slot(g, kMusicWorldMap);
    f.map_scroll_x = kWorldMapScrollStart;
    f.map_scroll_y = 0;
    set_dac_block_0_15(g, tables::kWorldMapPalette);
    g.st.video.display_blanked = false;
    start_scroll_screen(f, ScrollScreen::WorldMap);
    const tables::MapNode node = tables::kMapNodes[g.st.game.current_level];
    ScrollView& view = f.display.scroll;
    view.x = kWorldMapScrollStart;
    view.marker_x = static_cast<i16>((node.x / 8) * 8);
    view.marker_y = static_cast<u8>(node.y - 32);
    view.marker_frame = tables::kMapMarkerFrame;
    m.phase = WorldMapPhase::ScrollShow;
}

Pace step_show_world_map_scroll_in(Sim& g) {
    FrontendState& f = g.st.frontend;
    WorldMapMachine& m = f.world_map;
    for (;;) {
        switch (m.phase) {
        case WorldMapPhase::ScrollShow:
            poll_input_state(g);
            publish_screen(g);
            m.phase = WorldMapPhase::ScrollStep;
            return Pace::Retrace;
        case WorldMapPhase::ScrollStep: {
            f.display.scroll.x = f.map_scroll_x++;
            if (g.st.input.input_fire) {
                m.phase = WorldMapPhase::FadeOut;
                begin_fade_out_palette_to_black(g);
                break;
            }
            if (f.map_scroll_x >= kWorldMapScrollEnd) {
                m.hold = kWorldMapHoldRetraces;
                m.phase = WorldMapPhase::HoldShow;
                break;
            }
            m.phase = WorldMapPhase::ScrollShow;
            break;
        }
        case WorldMapPhase::HoldShow:
            publish_screen(g);
            m.phase = WorldMapPhase::HoldStep;
            return Pace::Retrace;
        case WorldMapPhase::HoldStep:
            poll_input_state(g);
            --m.hold;
            if (g.st.input.input_fire || m.hold == 0) {
                m.phase = WorldMapPhase::FadeOut;
                begin_fade_out_palette_to_black(g);
                break;
            }
            m.phase = WorldMapPhase::HoldShow;
            break;
        case WorldMapPhase::FadeOut: {
            const Pace p = step_fade_out_palette_to_black(g);
            if (p != Pace::Done) return p;
            g.st.input.last_scan_code = 0;
            g.st.per_life.outcome.game_end = GameEnd::None;
            m.phase = WorldMapPhase::Idle;
            return Pace::Done;
        }
        default: return Pace::Done;
        }
    }
}

}  // namespace pre2
