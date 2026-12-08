#include "runtime/scheduler.hpp"

namespace pre2 {

Scheduler::Event Scheduler::peek(LogicalTime limit, LogicalTime& at) const {
    Event event = Event::None;
    at = limit;
    // On a tie the timer tick comes first, then the retrace, then the audio block: a fixed
    // order, so that a run is a function of its input schedule.
    if (audio_running && next_audio_block <= at) {
        at = next_audio_block;
        event = Event::AudioBlock;
    }
    if (next_retrace <= at) {
        at = next_retrace;
        event = Event::Retrace;
    }
    if (next_timer_tick <= at) {
        at = next_timer_tick;
        event = Event::TimerTick;
    }
    return event;
}

void Scheduler::consume(Event event) {
    switch (event) {
        case Event::TimerTick:
            now = next_timer_tick;
            next_timer_tick = next_timer_tick + kTimerTick;
            ++turn_serial;
            break;
        case Event::Retrace:
            now = next_retrace;
            next_retrace = next_retrace + kRetrace;
            ++retrace_count;
            break;
        case Event::AudioBlock:
            now = next_audio_block;
            next_audio_block = next_audio_block + kAudioBlock;
            break;
        case Event::None:
            break;
    }
}

void Scheduler::start_audio_clock() {
    audio_running = true;
    next_audio_block = now + kAudioBlock;
}

void Scheduler::begin_wait(Pace pace) {
    waiting = pace;
    wait_retrace = retrace_count;
    wait_turn = turn_serial;
}

bool Scheduler::wait_over(bool frame_due) const {
    switch (waiting) {
        case Pace::Now:
        case Pace::Done:
            return true;
        case Pace::Frame:
            return frame_due;
        case Pace::Retrace:
            return retrace_count != wait_retrace;
        case Pace::Turn:
            return turn_serial != wait_turn;
    }
    return true;
}

}  // namespace pre2
