#include "audio/sequencer.hpp"

#include <iterator>

#include "audio/core/reference_data.hpp"

namespace pre2::audio {

namespace {

constexpr unsigned kEffectVolumeSlide = 0xA;
constexpr unsigned kEffectPositionJump = 0xB;
constexpr unsigned kEffectSetVolume = 0xC;
constexpr unsigned kEffectPatternBreak = 0xD;
constexpr unsigned kEffectSetSpeed = 0xF;

}  // namespace

void Sequencer::process_cell(u16 si, unsigned ch) {
    SequencerChannel& c = state_.channels[ch];
    c.volume_slide = 0;
    const ModuleCell cell = module_->cell(current_pattern_, si);
    const u16 w0 = cell.note_word;
    const u16 w2 = cell.effect_word;
    if ((w0 | w2) == 0) return;   // an empty cell changes nothing else

    const u8 b1 = static_cast<u8>(w0 >> 8);
    const u8 b2 = static_cast<u8>(w2 & 0xFF);   // instrument low nibble, effect command
    const u8 b3 = static_cast<u8>(w2 >> 8);     // effect parameter
    const u16 inst = static_cast<u16>((b2 >> 4) | (b1 & 0x10));   // 1..15, 0 = none (see Module)
    const u16 effect = static_cast<u16>(((b2 & 0x0Fu) << 8) | b3);
    c.effect = effect;

    // A module of 15 instruments can name a higher one in cells read past its patterns (a damaged
    // file); there is no such instrument here and the channel plays on.
    if (inst != 0 && inst <= module_->instrument_count()) {   // restart with the instrument
        const std::size_t index = inst - 1u;
        c.instrument = static_cast<u16>(index);
        c.volume = module_->instrument(index).volume;
        c.restarted = true;
        c.started = true;
    }
    const u16 note = w0 & 0x7FFFu;
    if (note != 0) {
        c.note = note;
        // The original indexes its step table with the note unchecked; the shipped songs only
        // have notes 1..36. A larger note (cells read past the patterns) keeps the old step.
        if (note < std::size(reference::kSteps)) c.step = reference::kSteps[note];
    }
    switch (effect >> 8) {
        case kEffectVolumeSlide: {
            const u16 hi = static_cast<u16>(b3 >> 4);
            c.volume_slide = hi != 0 ? hi : static_cast<u16>(0u - b3);
            break;
        }
        case kEffectPositionJump:
            state_.order = b3;
            state_.row = 0xFFFFu;   // the next row is 0
            break;
        case kEffectSetVolume: {
            u16 v = sx8(b3);
            if (v > 0x40u) v = 0x40u;   // unsigned: a negative parameter compares as large
            c.volume = v;
            break;
        }
        case kEffectPatternBreak:
            state_.row = sx8(static_cast<u8>(b3 - 1));
            state_.order = static_cast<u16>(state_.order + 1);
            break;
        case kEffectSetSpeed:
            state_.speed = b3;
            break;
        default:
            break;   // every other effect is ignored
    }
}

bool Sequencer::tick() {
    for (SequencerChannel& c : state_.channels) c.restarted = false;
    // 1. volume slides, clamped to 0..40h
    for (SequencerChannel& c : state_.channels) {
        if (c.volume_slide == 0) continue;
        u16 v = static_cast<u16>(c.volume + c.volume_slide);
        if (v & 0x8000u) v = 0;
        if (v > 0x40u) v = 0x40u;
        c.volume = v;
    }
    // 2. countdown; the row is processed when it reaches 0
    state_.tick_count = static_cast<u8>(state_.tick_count - 1);
    if (state_.tick_count != 0) return false;
    state_.tick_count = state_.speed;

    // 3. the cells of the current row; the pattern and the row address are latched before the
    //    four channels run, so a jump or a break in one channel does not move the others
    current_pattern_ = module_->order_byte(state_.order);
    const u16 si = static_cast<u16>((state_.row << 4) + module_->pattern_data_offset());
    processed_pattern_ = current_pattern_;
    processed_row_ = state_.row;
    for (unsigned ch = 0; ch < Module::kMaxChannels; ++ch) process_cell(static_cast<u16>(si + 4u * ch), ch);

    // 4. next row; at 64 the next order (kept while its low byte is at most the song length)
    state_.row = static_cast<u16>(state_.row + 1);
    if (state_.row != 0x40u) return true;
    u16 next = static_cast<u16>(state_.order + 1);
    if (module_->song_length() < static_cast<u8>(next)) next = 0;
    state_.order = next;
    state_.row = 0;
    return true;
}

}  // namespace pre2::audio
