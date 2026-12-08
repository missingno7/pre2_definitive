// Input: the keyboard interrupt's effects, the timer tick counters, the joystick calibration and
// PollInputState with the input log (recon c/system.c KeyboardIsr, CalibrateJoystick,
// ReadJoystickTimes, PollInputState; c/interrupts.c loc_07AD / loc_17C0; input.md, timing.md 2).
#include "game/input.hpp"

#include "core/keys.hpp"
#include "core/trap.hpp"
#include "game/sim.hpp"

namespace pre2 {

namespace {

constexpr u8 kScanEsc = 0x01;
constexpr u8 kScanF3 = 0x3D;

// The game port with no joystick (the reference machine): every line reads 1 (input.md 4).
constexpr u8 kAbsentGamePort = 0xFF;

// shr r/m8, cl with the 8086 count mask (system.c shr8).
constexpr u8 shr8(u8 v, u8 cl) {
    const unsigned n = cl & 31u;
    return n >= 8 ? u8{0} : static_cast<u8>(v >> n);
}

// ReadJoystickTimes (MODULE1 cs:0D5F): CF = 1 (returns false) when JoystickShift bit 7 is set,
// JoystickInhibit != 0 or the selected axis lines are not low before the trigger. The reference
// machine has no joystick, so a timing read with a selected port is never reached.
bool read_joystick_times(Sim& g, u16& x, u16& y) {
    const Joystick& j = g.st.input.joystick;
    if (j.joystick_shift & 0x80) return false;
    if (j.joystick_inhibit != 0) return false;
    if (shr8(kAbsentGamePort, j.joystick_shift) & 3) return false;
    (void)x;
    (void)y;
    unreachable_quirk("ReadJoystickTimes: a joystick port with quiet axis lines (no game-port model)");
}

u8 key(const Sim& g, Key k) { return g.st.input.key_down_table[key_index(k)]; }

// The playback read of one log word at byte offset `cursor` (003Fh + cursor).
InputLogEntry log_word_at(const Sim& g, u16 cursor) {
    const std::size_t index = cursor / 2u;
    if (index < kInputLogEntries) return g.st.input_log.entries[index];
    if (index == kInputLogEntries) {
        // 083Dh..083Eh: DemoExpertFlag, DemoStartLevel read as one more entry.
        return InputLogEntry{g.st.input_log.demo_expert_flag, g.st.input_log.demo_start_level};
    }
    // unresolved.md M4: replay past the 800h-byte log (only a log whose end falls inside the
    // world-map polls; no shipped or session-made log) stops at the log end: the end word.
    return InputLogEntry{lo8(kInputLogEnd), hi8(kInputLogEnd)};
}

}  // namespace

// KeyboardIsr (MODULE1 cs:1823) for one byte from port 60h. DosCallActive is always 0 here: file
// loads take no logical time, so no keyboard byte arrives during a DOS call.
KeyboardResult keyboard_byte(Sim& g, u8 code) {
    InputState& in = g.st.input;
    in.last_scan_code = code;
    if (code == kScanEsc) return KeyboardResult{true};      // the quit path (runtime)
    if (code == kScanF3) {
        AudioState& a = g.st.audio;
        a.sound_state = static_cast<u8>(a.sound_state ^ 1);
        g.out.audio.push_back(AudioCommand{AudioCommandKind::OutputToggle, static_cast<u16>(a.sound_state & 1), {}});
        // SbDetected = cfg.sound (STATE_MAP); without a device the speaker gate (port 61h) is
        // machine only.
        if (g.cfg.sound && (a.sound_state & 1)) {
            g.out.audio.push_back(AudioCommand{AudioCommandKind::OutputStart, 0, {}});   // StartSbBlock
        }
    }
    in.key_down_table[code & 0x7F] = (in.last_scan_code & 0x80) ? u8{0x00} : u8{0xFF};
    return KeyboardResult{};
}

// The INT 08h tick path (MODULE1 loc_07AD, loc_17C0). The BIOS duties of loc_17C0 (floppy motor,
// day counter) are never read by the game.
void timer_tick(Sim& g) {
    Clocks& c = g.st.clocks;
    c.timer_tick_count = static_cast<u16>(c.timer_tick_count + 1);
    c.slow_tick_divider = static_cast<u8>((c.slow_tick_divider + 1) & 3);
    if (c.slow_tick_divider != 0) return;
    const u32 slow = ((static_cast<u32>(c.slow_tick_count_high) << 16) | c.slow_tick_count) + 1u;
    c.slow_tick_count = static_cast<u16>(slow);
    c.slow_tick_count_high = static_cast<u16>(slow >> 16);
}

// CalibrateJoystick (MODULE1 cs:0CBC) on the reference machine (no joystick: the port reads all
// ones). Each attempt finds both line pairs busy, selects no port and fails the read; the
// candidates are swapped after the first two failures; the third leaves JoystickShift = FFh.
void calibrate_joystick(Sim& g) {
    Joystick& j = g.st.input.joystick;
    j.joy_calibrate_tries = 3;
    for (;;) {
        j.joystick_inhibit = 0;
        j.joystick_timeout = 0x320;
        u8 ah = 3;
        // 0C80h samples of the untriggered port; every sample is the same.
        const u8 al = kAbsentGamePort;
        if (al & 3) ah &= 2;
        if (al & 0x0C) ah &= 1;
        u8 shift = 0xFF;
        if (ah & 2) shift = j.joy_shift_b;
        if (ah & 1) shift = j.joy_shift_a;
        j.joystick_shift = shift;

        u16 x = 0, y = 0;
        if (read_joystick_times(g, x, y) && x < 0x320 && y < 0x320 && x != 0 && y != 0) {
            j.joy_left_limit = static_cast<u16>(x - (x >> 2));
            const u16 hx = static_cast<u16>((x >> 1) + x);
            j.joy_right_limit = hx;
            j.joy_up_limit = static_cast<u16>(y - (y >> 2));
            const u16 hy = static_cast<u16>((y >> 2) + y);
            j.joy_down_limit = hy;
            const u16 m = hx < hy ? hy : hx;
            j.joystick_timeout = static_cast<u16>(m << 1);
            return;
        }
        j.joy_calibrate_tries = static_cast<u8>(j.joy_calibrate_tries - 1);
        if (j.joy_calibrate_tries == 0) {
            j.joystick_shift = 0xFF;
            return;
        }
        const u8 t = j.joy_shift_a;
        j.joy_shift_a = j.joy_shift_b;
        j.joy_shift_b = t;
    }
}

// PollInputState (MODULE1 cs:0DC1).
void poll_input_state(Sim& g) {
    InputState& in = g.st.input;
    InputLog& log = g.st.input_log;
    if (log.demo_playback != 0) {
        // Playback: one log word per poll; any keyboard byte since the last clear ends the demo.
        if (in.last_scan_code != 0) g.st.per_life.end_signal = 1;
        u16 si = log.input_log_cursor;
        u8 al;
        if (si != 0 && log.demo_repeat_count != 0) {
            log.demo_repeat_count = static_cast<u8>(log.demo_repeat_count - 1);
            al = log.demo_input_value;
        } else {
            const InputLogEntry w = log_word_at(g, si);
            si = static_cast<u16>(si + 2);
            // quirk (input.md 6): the end word still applies its value AAh for this poll.
            if (make16(w.value, w.count) == kInputLogEnd) g.st.per_life.end_signal = 1;
            log.input_log_cursor = si;
            log.demo_input_value = w.value;
            log.demo_repeat_count = w.count;
            al = w.value;
        }
        in.input_left = static_cast<u8>(al & 1);
        in.input_right = static_cast<u8>((al >> 1) & 1);
        in.input_up = static_cast<u8>((al >> 2) & 1);
        in.input_down = static_cast<u8>((al >> 3) & 1);
        in.input_fire = static_cast<u8>((al >> 4) & 1);
        in.input_look = static_cast<u8>((al >> 5) & 1);
    }
    if (log.demo_playback == 1) return;

    // Live: joystick, then the keyboard groups (input.md 5).
    in.input_up = 0;
    in.input_down = 0;
    in.input_right = 0;
    in.input_left = 0;
    in.input_fire = 0;
    in.input_look = 0;
    u16 x = 0, y = 0;
    if (read_joystick_times(g, x, y)) {
        const Joystick& j = in.joystick;
        if (x <= j.joy_left_limit) in.input_left = 0xFF;
        else if (x >= j.joy_right_limit) in.input_right = 0xFF;
        if (y <= j.joy_up_limit) in.input_up = 0xFF;
        else if (y >= j.joy_down_limit) in.input_down = 0xFF;
    }
    in.input_up = static_cast<u8>(in.input_up | key(g, Key::Up) | key(g, Key::Sc7C) | key(g, Key::Grave) | key(g, Key::Q));
    in.input_down = static_cast<u8>(in.input_down | key(g, Key::Down) | key(g, Key::Sc7B) | key(g, Key::PadMinus) | key(g, Key::A));
    in.input_right = static_cast<u8>(in.input_right | key(g, Key::Right) | key(g, Key::Sc79) | key(g, Key::PadPlus) | key(g, Key::Semicolon));
    in.input_left = static_cast<u8>(in.input_left | key(g, Key::Left) | key(g, Key::Sc7A) | key(g, Key::Backslash) | key(g, Key::L));
    in.input_fire = static_cast<u8>(in.input_fire | key(g, Key::Enter) | key(g, Key::Space) | key(g, Key::Sc74) | key(g, Key::F11));
    // InputLook: keypad 5 (input.md 5, "Look - closed": the look-around control).
    in.input_look = static_cast<u8>(in.input_look | key(g, Key::Pad5));

    // Recording: run-length coded while the cursor is below 7FCh.
    const u16 si = log.input_log_cursor;
    if (si >= kInputLogRecordLimit) return;
    u8 al = 0;
    al = static_cast<u8>((al << 1) | (in.input_look & 1));
    al = static_cast<u8>((al << 1) | (in.input_fire & 1));
    al = static_cast<u8>((al << 1) | (in.input_down & 1));
    al = static_cast<u8>((al << 1) | (in.input_up & 1));
    al = static_cast<u8>((al << 1) | (in.input_right & 1));
    al = static_cast<u8>((al << 1) | (in.input_left & 1));
    const std::size_t index = si / 2u;
    if (si == 0) {
        log.demo_start_level = g.st.game.current_level;
    } else if (log.entries[index - 1].value == al && log.entries[index - 1].count != 0xFF) {
        log.entries[index - 1].count = static_cast<u8>(log.entries[index - 1].count + 1);
        return;
    }
    log.entries[index] = InputLogEntry{al, 0};
    log.input_log_cursor = static_cast<u16>(si + 2);
}

}  // namespace pre2
