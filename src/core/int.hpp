// Fixed-width integer vocabulary and the arithmetic idioms of the original program.
//
// The game computes in 8- and 16-bit two's-complement integers with wrap-around, arithmetic
// right shifts and a few saturating idioms. These helpers name those operations so that the
// translated routines read like the algorithm and never rely on signed overflow.
#pragma once

#include <cstdint>

namespace pre2 {

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using i8 = std::int8_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;

// Reinterpretations (two's complement, defined in C++20).
constexpr i16 s16(u16 v) { return static_cast<i16>(v); }
constexpr i8 s8(u8 v) { return static_cast<i8>(v); }
constexpr u16 w16(int v) { return static_cast<u16>(v); }   // truncate to 16 bits (wraps)
constexpr u8 b8(int v) { return static_cast<u8>(v); }      // truncate to 8 bits (wraps)

// The value of an int computation as the original's 16-bit arithmetic leaves it: the low 16 bits,
// read as signed (C++20 defines the wrap). For results stored into a signed 16-bit field where
// the wrap is part of the game (a position or speed that overflows, a difference of positions).
constexpr i16 wrap16(int v) { return static_cast<i16>(v); }

// The bit pattern of a signed field, for the few places where the original compares, shifts or
// stores a signed quantity as unsigned (each use says why).
constexpr u16 as_unsigned(i16 v) { return static_cast<u16>(v); }
constexpr u8 as_unsigned(i8 v) { return static_cast<u8>(v); }

// cbw: a byte sign-extended to a word.
constexpr u16 sx8(u8 v) { return static_cast<u16>(static_cast<i16>(static_cast<i8>(v))); }

constexpr u8 lo8(u16 v) { return static_cast<u8>(v); }
constexpr u8 hi8(u16 v) { return static_cast<u8>(v >> 8); }
constexpr u16 make16(u8 lo, u8 hi) { return static_cast<u16>(lo | (hi << 8)); }
constexpr u16 with_lo8(u16 v, u8 lo) { return static_cast<u16>((v & 0xFF00u) | lo); }
constexpr u16 with_hi8(u16 v, u8 hi) { return static_cast<u16>((v & 0x00FFu) | (hi << 8)); }

// sar: arithmetic shift right of a 16-bit / 8-bit value, result as the same-width pattern.
constexpr u16 sar16(u16 v, unsigned n) { return static_cast<u16>(static_cast<i16>(v) >> n); }
constexpr u8 sar8(u8 v, unsigned n) { return static_cast<u8>(static_cast<i8>(v) >> n); }

constexpr u16 neg16(u16 v) { return static_cast<u16>(0u - v); }
constexpr u8 neg8(u8 v) { return static_cast<u8>(0u - v); }
constexpr u16 abs16(u16 v) { return s16(v) < 0 ? neg16(v) : v; }

// add 1 / sbb 0 and sub 1 / adc 0: counters that stop at their limit instead of wrapping.
constexpr u8 sat_inc8(u8 v) { return v == 0xFF ? v : static_cast<u8>(v + 1); }
constexpr u8 sat_dec8(u8 v) { return v == 0 ? v : static_cast<u8>(v - 1); }
constexpr u16 sat_inc16(u16 v) { return v == 0xFFFF ? v : static_cast<u16>(v + 1); }
constexpr u16 sat_dec16(u16 v) { return v == 0 ? v : static_cast<u16>(v - 1); }

// rol r16, n with the count taken modulo 16.
constexpr u16 rol16(u16 v, unsigned n) {
    n &= 15;
    return n ? static_cast<u16>((v << n) | (v >> (16 - n))) : v;
}

}  // namespace pre2
