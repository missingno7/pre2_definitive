// The pickup types: a pickup's frame number minus kTypeBase (items-and-scoring.md 3). The contact
// pass acts by type (effects_contacts.cpp); a checkpoint restart brings some of them back
// (runtime play_level_state.cpp).
#pragma once

#include <array>
#include <optional>

#include "core/int.hpp"

namespace pre2::pickup {

inline constexpr u16 kTypeBase = 0x35;
inline constexpr u16 kWaterTap = 0x91;   // frame C6h: an ordinary tally item that also makes the flies flee
inline constexpr u16 kOpenExit = 0xE2;
inline constexpr u16 kWarp = 0x102;
inline constexpr u16 kCheckpoint = 0xE4;
inline constexpr u16 kExtraLife = 0xAE;
inline constexpr u16 kClub = 0x0D, kHammer = 0xB6, kAxe = 0x2C, kDoubleAxe = 0xE0;
inline constexpr u16 kLastFood = 0x14;           // 00h..14h: food, a piece of energy each
inline constexpr u16 kFirstBonusLetter = 0x27;   // 27h..2Bh: B, O, N, U, S (15h..26h: nothing)
// The original tests "<= 2Ch" for the letters (recon c/effects.c loc_8524), but 2Ch is the axe,
// tested first: the letter range really ends at 2Bh, and 15h..26h take the sound and nothing else.
inline constexpr u16 kLastBonusLetterRange = 0x2C;
// 2Dh..32h: the special items pot, lighter, stove, fork, knife, spoon (SpecialItemMask bits 0..5).
inline constexpr u16 kFirstSpecialItem = 0x2D;
inline constexpr u16 kLastSpecialItem = 0x32;
inline constexpr unsigned kLighterBit = 1;       // 2Eh: the lighter, opens the exits
inline constexpr u16 kLastBigBonus = 0x40;       // 33h..40h
inline constexpr u16 kFirstGlider = 0x41;        // 41h..4Ah: the hang glider
inline constexpr u16 kLastGlider = 0x4A;
inline constexpr u16 kLastTallyItem = 0xA6;      // 4Bh..A6h
inline constexpr u16 kSkull = 0xA7, kSkull2 = 0xA8;   // the poison skull (two sprites)
inline constexpr u16 kGrenade = 0xA9;
inline constexpr u16 kBomb = 0xAA;
inline constexpr u16 kEnergy = 0xAD;
inline constexpr u16 kLightSwitchOn = 0xB4;
inline constexpr u16 kLightSwitchOff = 0xB5;
inline constexpr u16 kFirstTallyIndexType = 0x39;   // ItemTallyCounts index = type - 39h

// The weapon pickups, by the weapon they give (PlayerWeaponType 0..3).
inline constexpr std::array<u16, 4> kWeapons = {kClub, kHammer, kAxe, kDoubleAxe};

// The weapon pickup `type` gives, if it is one.
constexpr std::optional<u8> weapon_of(u16 type) {
    for (u8 weapon = 0; weapon < kWeapons.size(); ++weapon) {
        if (kWeapons[weapon] == type) return weapon;
    }
    return std::nullopt;
}

}  // namespace pre2::pickup
