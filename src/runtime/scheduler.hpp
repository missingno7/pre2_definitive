// The logical clocks (timing.md section 9): timer tick, display retrace and audio block, on
// one exact logical time line. The scheduler owns no game rule: it tells the lifecycle when a
// wait is over and counts the events the game reads.
#pragma once

#include "core/int.hpp"
#include "core/logical_time.hpp"
#include "runtime/pace.hpp"

namespace pre2 {

struct Scheduler {
    LogicalTime now{};
    LogicalTime next_timer_tick = kTimerTick;
    LogicalTime next_retrace = kRetrace;
    LogicalTime next_audio_block{};
    bool audio_running = false;       // the block clock runs from the first output start

    u64 retrace_count = 0;            // retrace starts so far
    u64 turn_serial = 0;              // bumps at every timer tick and every key event

    // The wait in force and the counters it was issued at.
    Pace waiting = Pace::Now;
    u64 wait_retrace = 0;
    u64 wait_turn = 0;

    enum class Event : u8 { None, TimerTick, Retrace, AudioBlock };

    // The earliest clock event at or before `limit`, without consuming it.
    Event peek(LogicalTime limit, LogicalTime& at) const;
    // Consume `event` (as returned by peek): moves `now` to it and schedules the next one.
    void consume(Event event);

    void start_audio_clock();         // the next block completes one block period from now
    void note_key_event() { ++turn_serial; }

    void begin_wait(Pace pace);
    // Whether the wait in force is over. `frame_due` answers the WaitSoundTicks rule, which
    // reads the game's own tick counters.
    bool wait_over(bool frame_due) const;
};

}  // namespace pre2
