// Input: the keyboard's effects, the timer tick counters, the joystick calibration and the
// polling of the six game inputs with the input log of the demo (recon c/system.c KeyboardIsr,
// CalibrateJoystick, ReadJoystickTimes, PollInputState; c/interrupts.c, the timer interrupt;
// input.md, timing.md 2).
#include "game/input.hpp"

#include <initializer_list>
#include <utility>

#include "core/keys.hpp"
#include "core/trap.hpp"
#include "game/sim.hpp"

namespace pre2 {

namespace {

// The game port with no joystick (the reference machine): every line reads 1 (input.md 4). Lines
// 0..1 are joystick A's axes, lines 2..3 joystick B's.
constexpr u8 kAbsentGamePort = 0xFF;
constexpr u8 kJoystickAAxes = 0x03;
constexpr u8 kJoystickBAxes = 0x0C;
constexpr u8 kNoJoystick = 0xFF;            // JoystickShift: no joystick selected
constexpr u16 kJoystickTimeout = 800;       // the axis timing limit while calibrating

// The game inputs in an input log entry (InputLogEntry::value).
constexpr u8 kLogLeft = 0x01;
constexpr u8 kLogRight = 0x02;
constexpr u8 kLogUp = 0x04;
constexpr u8 kLogDown = 0x08;
constexpr u8 kLogFire = 0x10;
constexpr u8 kLogLook = 0x20;

// The keys of each game input (input.md 5). Sc7x are identities no AT key produces; the original
// reads them all the same. Grey arrows and the keypad share identities (Key::Up is keypad 8).
constexpr std::initializer_list<Key> kUpKeys = {Key::Up, Key::Sc7C, Key::Grave, Key::Q};
constexpr std::initializer_list<Key> kDownKeys = {Key::Down, Key::Sc7B, Key::PadMinus, Key::A};
constexpr std::initializer_list<Key> kRightKeys = {Key::Right, Key::Sc79, Key::PadPlus, Key::Semicolon};
constexpr std::initializer_list<Key> kLeftKeys = {Key::Left, Key::Sc7A, Key::Backslash, Key::L};
constexpr std::initializer_list<Key> kFireKeys = {Key::Enter, Key::Space, Key::Sc74, Key::F11};
constexpr std::initializer_list<Key> kLookKeys = {Key::Pad5};   // look around (input.md 5)

// The port lines of the joystick that `shift` selects: the port byte shifted right by `shift`,
// the count taken modulo 32 as the original's byte shift does (8 or more leaves 0).
constexpr u8 selected_port_lines(u8 port, u8 shift) {
    const unsigned count = shift & 31u;
    return count >= 8 ? u8{0} : static_cast<u8>(port >> count);
}

// Original: ReadJoystickTimes. Returns false when no joystick is selected, reading is inhibited,
// or the selected axes do not read low before the timing starts. The reference machine has no
// joystick, so a timing read of a selected port is never reached.
bool read_joystick_axes(Sim& g, u16& x, u16& y) {
    const Joystick& j = g.st.input.joystick;
    if (j.joystick_shift & 0x80) return false;
    if (j.joystick_inhibit != 0) return false;
    if (selected_port_lines(kAbsentGamePort, j.joystick_shift) & kJoystickAAxes) return false;
    (void)x;
    (void)y;
    unreachable_quirk("ReadJoystickTimes: a joystick port with quiet axis lines (no game-port model)");
}

// FFh if any of the keys is held, else 0 (the key table's bytes ORed).
u8 any_key_held(const Sim& g, std::initializer_list<Key> keys) {
    u8 held = 0;
    for (const Key k : keys) held |= g.st.input.key_down_table[key_index(k)];
    return held;
}

// The log entry at byte offset `cursor` as playback reads it.
InputLogEntry log_entry_at(const Sim& g, u16 cursor) {
    const std::size_t index = cursor / 2u;
    if (index < kInputLogEntries) return g.st.input_log.entries[index];
    if (index == kInputLogEntries) {
        // the bytes after the log, the demo's mode and level, read as one more entry
        return InputLogEntry{g.st.input_log.demo_expert_flag, g.st.input_log.demo_start_level};
    }
    // unresolved.md M4: replay past the 800h-byte log (only a log whose end falls inside the
    // world-map polls; no shipped or session-made log) stops at the log end: the end word.
    return InputLogEntry{lo8(kInputLogEnd), hi8(kInputLogEnd)};
}

// The six inputs as a log entry value.
u8 encode_inputs(const InputState& in) {
    u8 bits = 0;
    if (in.input_left & 1) bits |= kLogLeft;
    if (in.input_right & 1) bits |= kLogRight;
    if (in.input_up & 1) bits |= kLogUp;
    if (in.input_down & 1) bits |= kLogDown;
    if (in.input_fire & 1) bits |= kLogFire;
    if (in.input_look & 1) bits |= kLogLook;
    return bits;
}

// A log entry value as the six inputs (each 0 or 1).
void decode_inputs(InputState& in, u8 bits) {
    in.input_left = (bits & kLogLeft) != 0;
    in.input_right = (bits & kLogRight) != 0;
    in.input_up = (bits & kLogUp) != 0;
    in.input_down = (bits & kLogDown) != 0;
    in.input_fire = (bits & kLogFire) != 0;
    in.input_look = (bits & kLogLook) != 0;
}

// Demo playback: the next poll's inputs from the log. Each entry holds its value for count + 1
// polls; any key byte since the runtime last cleared the last scan code ends the demo.
void play_back_inputs(Sim& g) {
    InputState& in = g.st.input;
    InputLog& log = g.st.input_log;
    if (in.last_scan_code != 0) g.st.per_life.end_signal = 1;
    u8 bits = 0;
    if (log.input_log_cursor != 0 && log.demo_repeat_count != 0) {
        --log.demo_repeat_count;
        bits = log.demo_input_value;
    } else {
        const InputLogEntry entry = log_entry_at(g, log.input_log_cursor);
        // quirk (input.md 6): the end word ends the demo but still applies its value AAh for this
        // poll
        if (make16(entry.value, entry.count) == kInputLogEnd) g.st.per_life.end_signal = 1;
        log.input_log_cursor += 2;
        log.demo_input_value = entry.value;
        log.demo_repeat_count = entry.count;
        bits = entry.value;
    }
    decode_inputs(in, bits);
}

// Recording: run-length coded into the log while it has room. The first entry also records the
// level the demo starts on.
void record_inputs(Sim& g) {
    InputLog& log = g.st.input_log;
    const u16 cursor = log.input_log_cursor;
    if (cursor >= kInputLogRecordLimit) return;
    const u8 bits = encode_inputs(g.st.input);
    const std::size_t index = cursor / 2u;
    if (cursor == 0) {
        log.demo_start_level = g.st.game.current_level;
    } else if (InputLogEntry& last = log.entries[index - 1]; last.value == bits && last.count != 0xFF) {
        ++last.count;
        return;
    }
    log.entries[index] = InputLogEntry{bits, 0};
    log.input_log_cursor = cursor + 2;
}

}  // namespace

// Original: KeyboardIsr. The original skips the key table while a DOS call runs; file loads take
// no logical time here, so no key byte arrives during one.
KeyboardResult keyboard_byte(Sim& g, u8 code) {
    InputState& in = g.st.input;
    in.last_scan_code = code;
    if (code == key_index(Key::Esc)) return KeyboardResult{true};   // the quit path (runtime)
    if (code == key_index(Key::F3)) {
        // F3 toggles the sound
        AudioState& a = g.st.audio;
        a.sound_state ^= 1;
        g.out.audio.push_back(AudioCommand{AudioCommandKind::OutputToggle, static_cast<u16>(a.sound_state & 1), {}});
        // SbDetected = cfg.sound (STATE_MAP); without a device the speaker gate (port 61h) is
        // machine only.
        if (g.cfg.sound && (a.sound_state & 1)) {
            g.out.audio.push_back(AudioCommand{AudioCommandKind::OutputStart, 0, {}});   // StartSbBlock
        }
    }
    // bit 7 of the code marks a release
    in.key_down_table[code & 0x7F] = (code & 0x80) != 0 ? u8{0x00} : u8{0xFF};
    return KeyboardResult{};
}

// Original: the timer interrupt's counters (c/interrupts.c). The BIOS duties of every 4th tick
// (floppy motor, day counter) are never read by the game.
void timer_tick(Sim& g) {
    Clocks& c = g.st.clocks;
    ++c.timer_tick_count;
    c.slow_tick_divider = (c.slow_tick_divider + 1) & 3;
    if (c.slow_tick_divider != 0) return;
    // the slow tick count is 32 bits, kept in two words
    const u32 slow = ((static_cast<u32>(c.slow_tick_count_high) << 16) | c.slow_tick_count) + 1u;
    c.slow_tick_count = static_cast<u16>(slow);
    c.slow_tick_count_high = static_cast<u16>(slow >> 16);
}

// Original: CalibrateJoystick, on the reference machine (no joystick: the port reads all ones).
// Each of the three tries finds the axis lines of both joysticks busy, selects none and fails the
// read; the two candidates are swapped after the first two failures; the third leaves no
// joystick selected.
void calibrate_joystick(Sim& g) {
    Joystick& j = g.st.input.joystick;
    j.joy_calibrate_tries = 3;
    for (;;) {
        j.joystick_inhibit = 0;
        j.joystick_timeout = kJoystickTimeout;
        // the original samples the untriggered port many times; every sample is the same
        const u8 port = kAbsentGamePort;
        const bool a_quiet = (port & kJoystickAAxes) == 0;
        const bool b_quiet = (port & kJoystickBAxes) == 0;
        u8 shift = kNoJoystick;
        if (b_quiet) shift = j.joy_shift_b;
        if (a_quiet) shift = j.joy_shift_a;
        j.joystick_shift = shift;

        u16 x = 0, y = 0;
        if (read_joystick_axes(g, x, y) && x < kJoystickTimeout && y < kJoystickTimeout && x != 0 && y != 0) {
            // the centre +-25% (right +50%) marks a direction
            j.joy_left_limit = static_cast<u16>(x - x / 4);
            j.joy_right_limit = static_cast<u16>(x + x / 2);
            j.joy_up_limit = static_cast<u16>(y - y / 4);
            j.joy_down_limit = static_cast<u16>(y + y / 4);
            const u16 longest = j.joy_right_limit < j.joy_down_limit ? j.joy_down_limit : j.joy_right_limit;
            j.joystick_timeout = static_cast<u16>(longest * 2);
            return;
        }
        if (--j.joy_calibrate_tries == 0) {
            j.joystick_shift = kNoJoystick;
            return;
        }
        std::swap(j.joy_shift_a, j.joy_shift_b);
    }
}

// Original: PollInputState. In demo playback (DemoPlayback 1) the inputs come from the log; live
// (0) they come from the joystick and the keyboard and are recorded. Any other value does both.
void poll_input_state(Sim& g) {
    InputState& in = g.st.input;
    const InputLog& log = g.st.input_log;
    if (log.demo_playback != 0) play_back_inputs(g);
    if (log.demo_playback == 1) return;

    in.input_up = 0;
    in.input_down = 0;
    in.input_right = 0;
    in.input_left = 0;
    in.input_fire = 0;
    in.input_look = 0;
    u16 x = 0, y = 0;
    if (read_joystick_axes(g, x, y)) {
        const Joystick& j = in.joystick;
        if (x <= j.joy_left_limit) in.input_left = 0xFF;
        else if (x >= j.joy_right_limit) in.input_right = 0xFF;
        if (y <= j.joy_up_limit) in.input_up = 0xFF;
        else if (y >= j.joy_down_limit) in.input_down = 0xFF;
    }
    in.input_up |= any_key_held(g, kUpKeys);
    in.input_down |= any_key_held(g, kDownKeys);
    in.input_right |= any_key_held(g, kRightKeys);
    in.input_left |= any_key_held(g, kLeftKeys);
    in.input_fire |= any_key_held(g, kFireKeys);
    in.input_look |= any_key_held(g, kLookKeys);

    record_inputs(g);
}

}  // namespace pre2
