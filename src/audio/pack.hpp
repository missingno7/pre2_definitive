#pragma once

#include <definitive/pack.hpp>

#include "audio/engine.hpp"

namespace pre2::audio {

void declare_audio(def::PackCatalog& catalog, const EngineAssets& assets);
constexpr std::uint64_t effect_binding(unsigned id) { return (10ull << 32) | id; }

}
