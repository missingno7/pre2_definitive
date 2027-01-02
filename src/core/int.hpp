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
