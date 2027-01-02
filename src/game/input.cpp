// Input: the keyboard's effects, the timer tick counters and the polling of the six game inputs
// with the input log of the demo (recon c/system.c KeyboardIsr, PollInputState; c/interrupts.c,
// the timer interrupt; input.md, timing.md 2).
//
// The reference machine has no joystick (input.md 4): its game port reads all ones, so
// CalibrateJoystick's three tries find the axis lines of both joysticks busy and select none,
// and ReadJoystickTimes, which PollInputState calls first, returns at once on every poll: the
// port selection it reads (JoystickShift 0 or 2, the two candidates, before the calibration; FFh,
// none, after it) leaves a line that reads 1, a busy axis. The calibration state (JoystickShift,
// the limits, the tries) is read only by those two routines, so neither the state nor the
// routines are kept: the inputs come from the keyboard alone, as on that machine.
#include "game/input.hpp"

#include <algorithm>
#include <initializer_list>

#include "core/keys.hpp"
#include "game/controls.hpp"
#include "game/player.hpp"
#include "game/sim.hpp"

namespace pre2 {

namespace {

// The keys of each game input (input.md 5). Sc7x are identities no AT key produces; the original
// reads them all the same. Grey arrows and the keypad share identities (Key::Up is keypad 8).
constexpr std::initializer_list<Key> kUpKeys = {Key::Up, Key::Sc7C, Key::Grave, Key::Q};
constexpr std::initializer_list<Key> kDownKeys = {Key::Down, Key::Sc7B, Key::PadMinus, Key::A};
constexpr std::initializer_list<Key> kRightKeys = {Key::Right, Key::Sc79, Key::PadPlus, Key::Semicolon};
constexpr std::initializer_list<Key> kLeftKeys = {Key::Left, Key::Sc7A, Key::Backslash, Key::L};
constexpr std::initializer_list<Key> kFireKeys = {Key::Enter, Key::Space, Key::Sc74, Key::F11};
constexpr std::initializer_list<Key> kLookKeys = {Key::Pad5};   // look around (input.md 5)

// Whether any of the keys is held (the original ORs their key table bytes: FFh, or 0).
bool any_key_held(const Sim& g, std::initializer_list<Key> keys) {
    u8 held = 0;
    for (const Key k : keys) held |= g.st.input.key_down_table[key_index(k)];
    return held != 0;
}

// The inputs a key belongs to.
u8 inputs_of(Key key) {
    const auto among = [key](std::initializer_list<Key> keys) { return std::find(keys.begin(), keys.end(), key) != keys.end(); };
    return static_cast<u8>((among(kLeftKeys) ? kInputLeft : 0) | (among(kRightKeys) ? kInputRight : 0) | (among(kUpKeys) ? kInputUp : 0) |
                           (among(kDownKeys) ? kInputDown : 0) | (among(kFireKeys) ? kInputFire : 0) | (among(kLookKeys) ? kInputLook : 0));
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

// The six inputs as a log entry value (the original tests bit 0 of each input's byte, which both
// FFh and 01h have).
u8 encode_inputs(const InputState& in) {
    u8 bits = 0;
    if (in.input_left) bits |= kInputLeft;
    if (in.input_right) bits |= kInputRight;
    if (in.input_up) bits |= kInputUp;
    if (in.input_down) bits |= kInputDown;
    if (in.input_fire) bits |= kInputFire;
    if (in.input_look) bits |= kInputLook;
    return bits;
}

void set_inputs(InputState& in, InputSource source, u8 bits) {
    in.source = source;
    in.input_left = (bits & kInputLeft) != 0;
    in.input_right = (bits & kInputRight) != 0;
    in.input_up = (bits & kInputUp) != 0;
    in.input_down = (bits & kInputDown) != 0;
    in.input_fire = (bits & kInputFire) != 0;
    in.input_look = (bits & kInputLook) != 0;
}

// Demo playback: the next poll's inputs from the log. Each entry holds its value for count + 1
// polls; any key byte since the runtime last cleared the last scan code ends the demo.
void play_back_inputs(Sim& g) {
    InputState& in = g.st.input;
    InputLog& log = g.st.input_log;
    if (in.last_scan_code != 0) g.st.per_life.outcome.game_end = GameEnd::GameOver;
    u8 bits = 0;
    if (log.input_log_cursor != 0 && log.demo_repeat_count != 0) {
        --log.demo_repeat_count;
        bits = log.demo_input_value;
    } else {
        const InputLogEntry entry = log_entry_at(g, log.input_log_cursor);
        // quirk (input.md 6): the end word ends the demo but still applies its value AAh for this
        // poll
        if (make16(entry.value, entry.count) == kInputLogEnd) g.st.per_life.outcome.game_end = GameEnd::GameOver;
        log.input_log_cursor += 2;
        log.demo_input_value = entry.value;
        log.demo_repeat_count = entry.count;
        bits = entry.value;
    }
    set_inputs(in, InputSource::DemoLog, bits);   // the original stores each as 0 or 1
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
    if ((code & 0x80) == 0 && in.key_down_table[code] == 0) note_input_press(g.st.controls, inputs_of(static_cast<Key>(code)));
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

// Original: PollInputState. In demo playback (DemoPlayback 1) the inputs come from the log; live
// (0) they come from the keyboard (no joystick: see the top of the file) and are recorded. Any
// other value does both.
void poll_input_state(Sim& g, InputPoll poll) {
    InputState& in = g.st.input;
    const InputLog& log = g.st.input_log;
    if (log.demo_playback != 0) play_back_inputs(g);
    if (log.demo_playback == 1) return;

    in.source = InputSource::Keyboard;
    in.input_up = any_key_held(g, kUpKeys);
    in.input_down = any_key_held(g, kDownKeys);
    in.input_right = any_key_held(g, kRightKeys);
    in.input_left = any_key_held(g, kLeftKeys);
    in.input_fire = any_key_held(g, kFireKeys);
    in.input_look = any_key_held(g, kLookKeys);

    if (poll == InputPoll::Hero && g.st.controls.requested) set_inputs(in, InputSource::Keyboard, responsive_inputs(g, encode_inputs(in)));

    if (poll != InputPoll::WithoutRecording) record_inputs(g);
}

bool life_keys_end_frame(Sim& g) {
    GameState& s = g.st;
    if (!s.per_life.outcome.respawn.running() && s.input.key_down_table[key_index(Key::F1)] != 0) {
        // F1: give up this life, respawning at this frame's end. With no life left the request
        // only ends the game, and the countdown wraps from 0 to FFh.
        kill_player(g);
        s.per_life.outcome.respawn.skip_frame();
        return true;
    }
    if (s.input.key_down_table[key_index(Key::F2)] != 0) {
        // F2: abandon the game. The original then waits while F2 is up; it was just seen down
        // and no key byte arrives in between, so the wait never runs.
        s.per_life.outcome.game_end = GameEnd::GameOver;
        return true;
    }
    return false;
}

}  // namespace pre2
