#include "audio/engine.hpp"

#include <cstring>
#include <stdexcept>
#include <utility>

#include "audio/core/audio_core.h"

namespace pre2::audio {

struct Engine::Impl {
    AudioCore* core = nullptr;
    ~Impl() { ac_destroy(core); }
};

Engine::Engine(const EngineAssets& assets) : impl_(std::make_unique<Impl>()) {
    if (assets.sample_bank.empty()) throw std::invalid_argument("audio: empty sample bank");
    AcSongInput songs[AC_SONG_SLOTS] = {};
    for (int i = 0; i < kSongSlots; ++i) {
        const SongFile& s = assets.songs[static_cast<std::size_t>(i)];
        if (s.decoded.empty()) continue;
        songs[i].decoded = s.decoded.data();
        songs[i].decoded_n = s.decoded.size();
        if (!s.packed.empty()) {
            songs[i].packed = s.packed.data();
            songs[i].packed_n = s.packed.size();
        }
    }
    impl_->core = ac_create(assets.sample_bank.data(), assets.sample_bank.size(), songs);
    if (!impl_->core) throw std::invalid_argument("audio: sample bank does not fit the converted allocation");
}

Engine::~Engine() = default;
Engine::Engine(Engine&&) noexcept = default;
Engine& Engine::operator=(Engine&&) noexcept = default;

CommandResult Engine::apply(const Command& c) {
    AudioCore* a = impl_->core;
    CommandResult r;
    const u8* tail = c.tail ? c.tail->data() : nullptr;
    switch (c.kind) {
    case CommandKind::DeviceInit: ac_device(a, c.id != 0, tail); break;
    case CommandKind::SoundEffect: ac_sfx(a, c.id); break;
    case CommandKind::SongBegin: ac_song_begin(a); break;
    case CommandKind::SongEnd: r.accepted = ac_song_end(a, c.id, tail) == 0; break;
    case CommandKind::OutputReady: ac_output_ready(a, c.id != 0); break;
    case CommandKind::OutputToggle: ac_output_toggle(a, c.id != 0); break;
    case CommandKind::OutputStart: {
        PcmBlock b;
        if (ac_output_start(a, b.data())) r.block = b;
        break;
    }
    default: r.accepted = false; break;
    }
    return r;
}

bool Engine::block_chain_armed() const { return ac_armed(impl_->core) != 0; }

std::optional<PcmBlock> Engine::mix_block() {
    PcmBlock b;
    if (!ac_complete(impl_->core, b.data())) return std::nullopt;
    return b;
}

Engine::DebugView Engine::debug_view() const {
    const AudioCore* a = impl_->core;
    return {{ac_debug_data(a), AC_DATA_BYTES}, {ac_debug_module(a), AC_MODULE_BYTES}, {ac_debug_sample(a), AC_SAMPLE_BYTES}};
}

}  // namespace pre2::audio
