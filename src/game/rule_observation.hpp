#pragma once

#include <variant>

#include "core/int.hpp"

namespace pre2 {

struct LifeReset {};
struct PlayerActionSelected { bool changed; };
struct BonusCompleted {};
struct CreatureSlotReserved { unsigned index; };
struct CreatureScriptStepped { u8 events; };
struct HitboxTested { bool landing; u8 depth; };
struct ParticleOriginSelected { i16 x; i16 y; };
struct ParticleFrameSelected { u16 frame; };

using RuleObservation = std::variant<LifeReset, PlayerActionSelected, BonusCompleted, CreatureSlotReserved,
                                     CreatureScriptStepped, HitboxTested, ParticleOriginSelected,
                                     ParticleFrameSelected>;

}  // namespace pre2
