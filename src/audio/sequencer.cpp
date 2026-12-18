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
constexpr u16 kMaxVolume = 0x40;
constexpr u16 kPatternRows = 64;

}  // namespace

void Sequencer::process_cell(u16 cell_at, unsigned channel) {
    SequencerChannel& c = state_.channels[channel];
    c.volume_slide = 0;
    const ModuleCell cell = module_->cell(current_pattern_, cell_at);
    const u16 note_word = cell.note_word;
    const u16 effect_word = cell.effect_word;
    if ((note_word | effect_word) == 0) return;   // an empty cell changes nothing else

    const u8 note_high = static_cast<u8>(note_word >> 8);
    const u8 command = static_cast<u8>(effect_word & 0xFF);     // instrument low nibble, effect command
    const u8 parameter = static_cast<u8>(effect_word >> 8);     // effect parameter
    const u16 inst = static_cast<u16>((command >> 4) | (note_high & 0x10));   // 1..15, 0 = none (see Module)
    const u16 effect = static_cast<u16>(((command & 0x0Fu) << 8) | parameter);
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
    const u16 note = note_word & 0x7FFFu;
    if (note != 0) {
        c.note = note;
        // The original indexes its step table with the note unchecked; the shipped songs only
        // have notes 1..36. A larger note (cells read past the patterns) keeps the old step.
        if (note < std::size(reference::kSteps)) c.step = reference::kSteps[note];
    }
    switch (effect >> 8) {
        case kEffectVolumeSlide: {
            // Up by the high nibble, else down by the low nibble (then the whole parameter).
            const u16 up = static_cast<u16>(parameter >> 4);
            c.volume_slide = up != 0 ? up : static_cast<u16>(0u - parameter);
            break;
        }
        case kEffectPositionJump:
            state_.order = parameter;
            state_.row = 0xFFFFu;   // the next row is 0
            break;
        case kEffectSetVolume: {
            u16 v = sx8(parameter);
            if (v > kMaxVolume) v = kMaxVolume;   // unsigned: a negative parameter compares as large
            c.volume = v;
            break;
        }
        case kEffectPatternBreak:
            state_.row = sx8(static_cast<u8>(parameter - 1));
            state_.order = static_cast<u16>(state_.order + 1);
            break;
        case kEffectSetSpeed:
            state_.speed = parameter;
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
        if (v > kMaxVolume) v = kMaxVolume;
        c.volume = v;
    }
    // 2. countdown; the row is processed when it reaches 0
    state_.tick_count = static_cast<u8>(state_.tick_count - 1);
    if (state_.tick_count != 0) return false;
    state_.tick_count = state_.speed;

    // 3. the cells of the current row; the pattern and the row address are latched before the
    //    four channels run, so a jump or a break in one channel does not move the others
    current_pattern_ = module_->order_byte(state_.order);
    const u16 row_at = static_cast<u16>((state_.row << 4) + module_->pattern_data_offset());
    processed_pattern_ = current_pattern_;
    processed_row_ = state_.row;
    for (unsigned channel = 0; channel < Module::kMaxChannels; ++channel)
        process_cell(static_cast<u16>(row_at + 4u * channel), channel);

    // 4. next row; at 64 the next order (kept while its low byte is at most the song length)
    state_.row = static_cast<u16>(state_.row + 1);
    if (state_.row != kPatternRows) return true;
    u16 next = static_cast<u16>(state_.order + 1);
    if (module_->song_length() < static_cast<u8>(next)) next = 0;
    state_.order = next;
    state_.row = 0;
    return true;
}

}  // namespace pre2::audio
