// The faithful tracker: the original's sequencer, not a ProTracker player. Original:
// TrackerTick, ProcessChannelCell and the effect handlers (src/MODULE1.ASM; c/sound.c of the
// reconstruction). Effects A (volume slide), B (position jump), C (set volume), D (pattern
// break) and F (speed) are played, every other command is ignored. Nothing is range checked.
#include "audio/core/core.hpp"

#include "audio/core/quirks.hpp"

namespace pre2::audio::core {

namespace {

constexpr u16 kRowsPerPattern = 64;
constexpr u32 kPatternBytes = 1024;   // 64 rows of 4 cells of 4 bytes

// Original: EffectVolumeSlide (Axy). A high nibble x slides up by x and ignores y; otherwise the
// slide is -y.
void volume_slide(Channel& c, u8 parameter) {
    const u16 up = static_cast<u16>(parameter >> 4);
    c.volume_slide = up != 0 ? up : static_cast<u16>(0u - parameter);
}

// Original: EffectPositionJump (Bxx). The order is the parameter, not checked against the song
// length; the row becomes 0xFFFF so that the row advance at the end of the tick makes it 0.
void position_jump(Song& song, u8 parameter) {
    song.order = parameter;
    song.row = 0xFFFF;
}

// Original: EffectSetVolume (Cxx). The parameter is sign-extended and limited to 40h as an
// unsigned word, so 80h..FFh give 40h.
void set_volume(Channel& c, u8 parameter) {
    const u16 volume = static_cast<u16>(static_cast<i8>(parameter));
    c.volume = volume > 0x40u ? u16{0x40} : volume;
}

// Original: EffectPatternBreak (Dxx). The next row is the parameter, binary rather than decimal:
// the row is set to parameter - 1 as a sign-extended byte and the row advance at the end of the
// tick adds the 1 back. D00 gives row 0, D40 advances the order once more, 41h..FFh are rows past
// the pattern (81h..FFh far past it, near 10000h). The order advances without the song-length
// check.
void pattern_break(Song& song, u8 parameter) {
    song.row = static_cast<u16>(static_cast<i8>(static_cast<u8>(parameter - 1)));
    ++song.order;
}

u16 module_word(const State& s, u32 base, u16 offset) {
    auto byte = [&](u16 at) {
        const u32 i = base + at;
        return i < s.module.size() ? s.module[i] : u8{0};
    };
    return static_cast<u16>(byte(offset) | byte(static_cast<u16>(offset + 1)) << 8);
}

// Original: ProcessChannelCell. A cell is the note word (the loader replaced the period by a
// note index; bit 12 of its high byte would be the instrument's high bit, which the loader's
// rewrite clears) and the effect word: instrument low nibble and command, then the parameter.
void play_cell(State& s, unsigned channel, u32 pattern_base, u16 cell) {
    Channel& c = s.channels[channel];
    c.volume_slide = 0;
    const u16 note_word = module_word(s, pattern_base, cell);
    const u16 effect_word = module_word(s, pattern_base, static_cast<u16>(cell + 2));
    if ((note_word | effect_word) == 0) return;   // an empty cell changes nothing else

    const u8 command_byte = static_cast<u8>(effect_word);
    const u8 parameter = static_cast<u8>(effect_word >> 8);
    const unsigned instrument = (command_byte >> 4) | ((note_word >> 8) & 0x10u);   // 0: none
    const unsigned command = command_byte & 0x0Fu;
    c.effect = static_cast<u16>(command << 8 | parameter);

    if (instrument != 0) {   // the instrument restarts from its first byte
        const Instrument& r = s.instruments[instrument - 1];
        c.instrument = static_cast<u16>(instrument - 1);
        c.position = 0;
        c.end = r.length;
        c.volume = r.volume;
        c.phase = 0;
    }
    const u16 note = note_word & 0x7FFFu;
    if (note != 0) {   // a note alone changes only the pitch
        c.note = note;
        c.step = note < std::size(reference::kSteps) ? reference::kSteps[note] : u16{0};   // every converted cell has one
    }
    switch (command) {
        case 0xA: volume_slide(c, parameter); break;
        case 0xB: position_jump(s.song, parameter); break;
        case 0xC: set_volume(c, parameter); break;
        case 0xD: pattern_break(s.song, parameter); break;
        case 0xF: s.song.speed = parameter; break;   // Original: EffectSetSpeed (used at the next row)
        default: break;                               // Original: IgnoreEffect
    }
}

}  // namespace

void tracker_tick(State& s) {
    Song& song = s.song;
    // 1. Volume slides, every tick: a negative sum gives 0, more than 40h gives 40h.
    for (Channel& c : s.channels) {
        if (c.volume_slide == 0) continue;
        u16 volume = static_cast<u16>(c.volume + c.volume_slide);
        if (volume & 0x8000u) volume = 0;
        if (volume > 0x40u) volume = 0x40;
        c.volume = volume;
    }
    // 2. The row is played when the tick count runs out; the speed is reloaded first, so an Fxx
    //    of this row takes effect at the next reload.
    song.ticks_left = static_cast<u8>(song.ticks_left - 1);
    if (song.ticks_left != 0) return;
    song.ticks_left = song.speed;

    // 3. The four cells of the row. The pattern and the row are fixed before the first cell, so a
    //    jump or a break in one channel does not move the others.
    const u32 pattern_base = static_cast<u32>(pattern_at_order(s, song.order)) * kPatternBytes;
    const u16 row_cell = static_cast<u16>((song.row << 4) + song.pattern_data_offset);
    for (unsigned channel = 0; channel < kChannels; ++channel)
        play_cell(s, channel, pattern_base, static_cast<u16>(row_cell + 4 * channel));

    // 4. The next row; after row 63 the next order, back to 0 when its low byte is past the song
    //    length (so orders 0..length are played, one more than the song has).
    ++song.row;
    if (song.row != kRowsPerPattern) return;
    u16 next = static_cast<u16>(song.order + 1);
    if (song.length < static_cast<u8>(next)) next = 0;
    song.order = next;
    song.row = 0;
}

}  // namespace pre2::audio::core
