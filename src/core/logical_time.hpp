// Exact logical time.
//
// The original runs on four independent oscillators (timing.md section 1): the timer tick, the
// display retrace, the audio block clock and, derived from the timer, the gameplay frame and
// the slow tick. Their periods are rationals with different denominators. Logical time is
// counted in a unit in which all of them, and a nanosecond, are whole numbers:
//
//   1 s = kUnitsPerSecond units, kUnitsPerSecond = 10^9 * 1007 * 596591
//
//   timer tick   16384 / 1193182 s = 8192 / 596591 s          (PIT divisor 0x4000)
//   retrace      800 * 449 / 25175000 s = 1796 / 125875 s      (125875 = 125 * 1007)
//   audio block  168 * 119 us                                  (DSP time constant 89h)
//   nanosecond   1 / 10^9 s
//
// A time is a whole number of seconds plus a fraction below one second, so it never
// overflows and comparisons are exact.
#pragma once

#include <compare>
#include <cstdint>

namespace pre2 {

inline constexpr std::int64_t kUnitsPerSecond = 1'000'000'000LL * 1007 * 596591;   // 6.0e17

struct LogicalDuration {
    std::int64_t sec = 0;
    std::int64_t frac = 0;   // 0 <= frac < kUnitsPerSecond

    static constexpr LogicalDuration from_units(std::int64_t units) {
        return {units / kUnitsPerSecond, units % kUnitsPerSecond};
    }
    static constexpr LogicalDuration from_ns(std::int64_t ns) {
        return {ns / 1'000'000'000LL, (ns % 1'000'000'000LL) * (kUnitsPerSecond / 1'000'000'000LL)};
    }
    // Whole nanoseconds, rounded down (for presentation only).
    constexpr std::int64_t to_ns() const {
        return sec * 1'000'000'000LL + frac / (kUnitsPerSecond / 1'000'000'000LL);
    }
    constexpr double seconds() const {   // presentation only
        return static_cast<double>(sec) + static_cast<double>(frac) / static_cast<double>(kUnitsPerSecond);
    }
    friend constexpr auto operator<=>(const LogicalDuration&, const LogicalDuration&) = default;
};

constexpr LogicalDuration operator+(LogicalDuration a, LogicalDuration b) {
    LogicalDuration r{a.sec + b.sec, a.frac + b.frac};
    if (r.frac >= kUnitsPerSecond) {
        r.frac -= kUnitsPerSecond;
        r.sec += 1;
    }
    return r;
}

constexpr LogicalDuration operator-(LogicalDuration a, LogicalDuration b) {
    LogicalDuration r{a.sec - b.sec, a.frac - b.frac};
    if (r.frac < 0) {
        r.frac += kUnitsPerSecond;
        r.sec -= 1;
    }
    return r;
}

using LogicalTime = LogicalDuration;   // time since the program started

// The clock periods of the reference (Sound Blaster) configuration.
inline constexpr LogicalDuration kTimerTick =
    LogicalDuration::from_units(8192LL * (kUnitsPerSecond / 596591));
inline constexpr LogicalDuration kRetrace =
    LogicalDuration::from_units(1796LL * (kUnitsPerSecond / 125875));
inline constexpr LogicalDuration kAudioSample =
    LogicalDuration::from_units(119LL * (kUnitsPerSecond / 1'000'000));
inline constexpr LogicalDuration kAudioBlock =
    LogicalDuration::from_units(168LL * 119LL * (kUnitsPerSecond / 1'000'000));

inline constexpr int kTimerTicksPerFrame = 3;       // WaitSoundTicks
inline constexpr int kTimerTicksPerSlowTick = 4;    // SlowTickDivider
inline constexpr int kAudioBlockSamples = 168;
inline constexpr int kAudioSampleRateNumerator = 1'000'000;   // 8403.36 Hz = 1e6 / 119
inline constexpr int kAudioSampleRateDenominator = 119;

}  // namespace pre2
