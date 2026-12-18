#include "audio/engine.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>
#include <vector>

#include "audio/core/core.hpp"
#include "audio/core/data_segment.hpp"
#include "audio/core/quirks.hpp"

namespace pre2::audio {

namespace {

// Where the effect bank's padding starts: after the eleven effects.
constexpr u32 effect_bank_end() {
    u32 n = 0;
    for (u16 length : kSfxLengths) n += length;
    return n;
}

}  // namespace

struct Engine::Impl {
    core::State state;
    // The pristine module files: a song is loaded from them again at every SongEnd.
    std::array<std::vector<u8>, kSongSlots> decoded;
    std::array<std::vector<u8>, kSongSlots> packed;
    // The original's data segment as reconstructed for debug_view, refreshed when stale.
    mutable std::vector<u8> data_segment = std::vector<u8>(core::kDataSegmentBytes, u8{0});
    mutable bool data_segment_stale = true;

    // Original: StartSbBlock. The chain (re)starts from the current play buffer, published as it
    // is: zeros at first, later the last block published (plus what a later mix spilled into it).
    std::optional<PcmBlock> start_output() {
        core::State& s = state;
        if (!s.device) return std::nullopt;
        s.armed = true;
        return block_at(s.blocks.play);
    }

    // Original: SbIrqHandler. The block that was mixed is published and the next one mixed into
    // the other buffer; gated off, the chain stops.
    std::optional<PcmBlock> complete_block() {
        core::State& s = state;
        if (!s.armed) return std::nullopt;
        s.armed = false;
        if (!s.device || !s.ready || !s.sound_on) return std::nullopt;
        std::swap(s.blocks.play, s.blocks.mix);
        // Published before the next mix: it can spill into this buffer.
        const PcmBlock out = block_at(s.blocks.play);
        s.armed = true;
        if (s.music) core::tracker_tick(s);
        core::mix_block(s);
        return out;
    }

    PcmBlock block_at(u16 offset) const {
        PcmBlock b;
        std::copy_n(state.blocks.bytes.begin() + offset, kBlockSamples, b.begin());
        return b;
    }
};

Engine::Engine(const EngineAssets& assets) : impl_(std::make_unique<Impl>()) {
    if (assets.sample_bank.empty()) throw std::invalid_argument("audio: empty sample bank");
    if (!core::load_effect_bank(impl_->state, assets.sample_bank))
        throw std::invalid_argument("audio: sample bank does not fit the converted allocation");
    for (std::size_t i = 0; i < kSongSlots; ++i) {
        const SongFile& song = assets.songs[i];
        impl_->decoded[i].assign(song.decoded.begin(), song.decoded.end());
        impl_->packed[i].assign(song.packed.begin(), song.packed.end());
    }
}

Engine::~Engine() = default;
Engine::Engine(Engine&&) noexcept = default;
Engine& Engine::operator=(Engine&&) noexcept = default;

CommandResult Engine::apply(const Command& c) {
    core::State& s = impl_->state;
    impl_->data_segment_stale = true;
    CommandResult r;
    switch (c.kind) {
        case CommandKind::DeviceInit:
            s.device = true;
            s.sound_on = true;
            s.music = c.id != 0;
            if (c.tail) std::copy(c.tail->begin(), c.tail->end(), s.effect_bank.begin() + effect_bank_end());
            break;
        case CommandKind::SoundEffect:
            if (s.device) core::start_effect(s, c.id);
            break;
        case CommandKind::SongBegin: s.ready = false; break;
        case CommandKind::SongEnd: {
            if (c.id >= kSongSlots || impl_->decoded[c.id].empty()) {
                r.accepted = false;
                break;
            }
            const std::span<const u8, kTailBytes> tail = c.tail ? std::span<const u8, kTailBytes>(*c.tail)
                                                                : std::span<const u8, kTailBytes>(reference::kSongTails[c.id]);
            core::load_song(s, impl_->decoded[c.id], impl_->packed[c.id], tail);
            break;
        }
        case CommandKind::OutputReady: s.ready = c.id != 0; break;
        case CommandKind::OutputToggle: s.sound_on = c.id != 0; break;
        case CommandKind::OutputStart: r.block = impl_->start_output(); break;
        default: r.accepted = false; break;
    }
    return r;
}

bool Engine::block_chain_armed() const { return impl_->state.armed; }

std::optional<PcmBlock> Engine::mix_block() {
    impl_->data_segment_stale = true;
    return impl_->complete_block();
}

Engine::DebugView Engine::debug_view() const {
    const Impl& m = *impl_;
    if (m.data_segment_stale) {
        core::write_data_segment(m.state, std::span<u8, core::kDataSegmentBytes>(m.data_segment.data(), core::kDataSegmentBytes));
        m.data_segment_stale = false;
    }
    return {m.data_segment, m.state.module, m.state.effect_bank};
}

}  // namespace pre2::audio
