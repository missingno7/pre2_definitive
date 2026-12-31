#include "audio/enhanced_engine.hpp"
#include <definitive/music_stream.hpp>
#include <definitive/pack.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <numbers>
#include <definitive/sample_sinc.hpp>
#include <definitive/sound_dsp.hpp>
#include <definitive/spatial.hpp>
#include <optional>
#include <stdexcept>
#include <vector>

namespace pre2::audio {

namespace {

// ---- constants of the mix ---------------------------------------------------------------------

constexpr double kBaseRate = static_cast<double>(kAudioSampleRateNumerator) / kAudioSampleRateDenominator;   // 8403.36 Hz
constexpr float kMusicVoiceGain = 0.40f;     // a music channel at volume 64, in its own ear
constexpr float kEffectVoiceGain = 0.55f;    // a centred sound effect, per ear
constexpr float kLimiterKnee = 0.80f;        // below this the signal passes unchanged
constexpr double kGateRampMs = 5.0;          // fade in/out when the output starts or stops
constexpr double kStartRampMs = 0.4;         // a voice that starts fades in over this
constexpr double kGhostRampMs = 2.0;         // a voice that is replaced fades out over this
constexpr double kVolumeRampMs = 1.0;        // a volume or pan change glides over this
constexpr double kBusRampMs = 15.0;          // music / effects gain changes
constexpr double kDcBlockHz = 5.0;           // high-pass that removes the DC offset of the samples
constexpr double kEndFadeSamples = 4.0;      // a one-shot sample fades over its last source samples
constexpr std::size_t kGhosts = 24;


constexpr std::array<u16, kSfxCount + 1> sfx_starts() {
    std::array<u16, kSfxCount + 1> s{};
    u16 acc = 0;
    for (std::size_t i = 0; i < kSfxCount; ++i) {
        s[i] = acc;
        acc = static_cast<u16>(acc + kSfxLengths[i]);
    }
    s[kSfxCount] = acc;
    return s;
}
constexpr std::array<u16, kSfxCount + 1> kSfxStarts = sfx_starts();

// ---- exact time arithmetic ---------------------------------------------------------------------

// ceil(a * b / c) for a, b < 2^63, c < 2^63, result below 2^63 (a 128-bit product, shift-subtract
// division; used a few times per chunk).
u64 mul_div_ceil(u64 a, u64 b, u64 c) {
    const u64 a_lo = a & 0xFFFFFFFFu, a_hi = a >> 32, b_lo = b & 0xFFFFFFFFu, b_hi = b >> 32;
    const u64 p0 = a_lo * b_lo, p1 = a_lo * b_hi, p2 = a_hi * b_lo, p3 = a_hi * b_hi;
    const u64 mid = (p0 >> 32) + (p1 & 0xFFFFFFFFu) + (p2 & 0xFFFFFFFFu);
    const u64 lo = (p0 & 0xFFFFFFFFu) | (mid << 32);
    const u64 hi = p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
    u64 rem = 0, q = 0;
    for (int i = 127; i >= 0; --i) {
        const u64 bit = i >= 64 ? (hi >> (i - 64)) & 1u : (lo >> i) & 1u;
        rem = (rem << 1) | bit;
        q <<= 1;
        if (rem >= c) {
            rem -= c;
            q |= 1u;
        }
    }
    return rem != 0 ? q + 1 : q;
}

u64 units_of(LogicalDuration d) { return static_cast<u64>(d.sec) * static_cast<u64>(kUnitsPerSecond) + static_cast<u64>(d.frac); }

// ---- a voice -----------------------------------------------------------------------------------------

struct Voice {
    const float* data = nullptr;
    u32 length = 0;
    u32 loop_start = 0, loop_end = 0;   // loop_end > loop_start: the voice loops
    double pos = 0.0;                   // source samples
    double rate = 0.0;                  // source samples per second
    bool wrapped = false;               // has passed the loop end at least once
    bool active = false;
    bool dying = false;                 // fading out to be dropped
    bool music = true;                  // bus
    int effect_id = -1;
    u64 serial = 0;
    def::GainRamp left, right;

    bool loops() const { return loop_end > loop_start; }

    float fetch(long n) const {
        if (loops()) {
            if (n < 0) return 0.0f;
            if (wrapped && n < static_cast<long>(loop_start)) {
                const long len = static_cast<long>(loop_end - loop_start);
                while (n < static_cast<long>(loop_start) && len > 0) n += len;
                if (n < 0) return 0.0f;
            }
            if (n >= static_cast<long>(loop_end)) {
                const long len = static_cast<long>(loop_end - loop_start);
                n = static_cast<long>(loop_start) + (n - static_cast<long>(loop_start)) % len;
            }
            return data[n];
        }
        return n >= 0 && n < static_cast<long>(length) ? data[n] : 0.0f;
    }

    float interpolate(double advance) const {
        const auto frame = static_cast<long>(std::floor(pos));
        const auto radius = def::detail::sample_sinc_half;
        const auto limit = static_cast<long>(loops() ? loop_end : length);
        if (advance <= 1.0 && frame >= radius - 1 && frame + radius < limit)
            return def::sample_sinc(pos, advance, [this](std::int64_t sample) { return data[sample]; });
        return def::sample_sinc(pos, advance, [this](std::int64_t sample) {
            return fetch(static_cast<long>(sample));
        });
    }
};

}  // namespace

// ---- the engine ----------------------------------------------------------------------------------------

struct EnhancedEngine::Impl {
    struct Event {
        LogicalTime at;
        Command command;
        float pan;
    };

    u32 rate = 0;
    std::vector<float> bank;                                  // the effect bank, signed 8-bit / 128
    std::array<std::optional<Module>, kSongSlots> modules;
    std::optional<Sequencer> sequencer;
    bool song_loaded = false;
    MusicReplacements replacements{};
    unsigned song_slot{};
    struct Recording {
        def::MusicStream stream;
        def::GainRamp gain{0};
        double frame{};
        bool started{};
    };
    Recording recording, outgoing;

    // the original's gating of sound
    bool device = false, enabled = false, ready = false, music_path = false, armed = false;
    LogicalTime next_boundary{};

    std::deque<Event> events;
    LogicalTime last_submitted{};
    LogicalTime cursor{};

    static constexpr std::size_t kMusicVoices = 4;
    std::array<Voice, kMusicVoices> music;
    std::array<Voice, kEffectVoices> effects;
    std::array<Voice, kGhosts> ghosts;
    u64 serial = 0;

    def::GainRamp gate, music_bus, effects_bus;
    std::array<def::DcBlocker, 2> dc;
    float dc_r = 1.0f;
    bool spatial = true;
    EnhancedStats stats;

    std::size_t frames_of(double ms) const { return std::max<std::size_t>(1, static_cast<std::size_t>(std::lround(ms * 1e-3 * rate))); }

    // ---- voices ----

    void ghost(Voice& v) {
        if (!v.active || v.dying) {
            v.active = false;
            return;
        }
        Voice* slot = nullptr;
        for (Voice& g : ghosts) {
            if (!g.active) {
                slot = &g;
                break;
            }
        }
        if (!slot) {   // all fading: the oldest goes
            slot = &ghosts[0];
            for (Voice& g : ghosts)
                if (g.serial < slot->serial) slot = &g;
        }
        *slot = v;
        slot->dying = true;
        slot->left.set(0.0f, frames_of(kGhostRampMs));
        slot->right.set(0.0f, frames_of(kGhostRampMs));
        v.active = false;
    }

    void set_loop(Voice& v, const ModuleInstrument& in) {
        v.loop_start = v.loop_end = 0;
        if (in.loop_length > 2) {
            const u32 end = std::min<u32>(static_cast<u32>(in.loop_start) + in.loop_length, in.length);
            if (in.loop_start < end) {
                v.loop_start = in.loop_start;
                v.loop_end = end;
            }
        }
    }

    // After a tracker tick: restart, retune and re-level the four music voices.
    void apply_tracker() {
        const SequencerState& s = sequencer->state();
        const std::size_t ramp = frames_of(kVolumeRampMs);
        for (std::size_t channel = 0; channel < music.size(); ++channel) {
            const SequencerChannel& c = s.channels[channel];
            Voice& v = music[channel];
            if (c.restarted) {
                ghost(v);
                const ModuleInstrument& in = sequencer->module().instrument(c.instrument);
                v = Voice();
                v.music = true;
                if (in.length == 0) continue;
                v.data = in.data.data();
                v.length = in.length;
                set_loop(v, in);
                v.active = true;
                v.serial = ++serial;
                v.left.jump(0.0f);
                v.right.jump(0.0f);
            }
            if (!v.active) continue;
            // The step is a signed 8.8 increment on top of one source sample per output sample: the
            // original's mixer reads one byte and then adds the high byte of (phase + step) as a
            // signed correction. So a note plays at 1 + step / 256 times 8403.36 Hz (C-2 = 1.0).
            v.rate = (1.0 + static_cast<double>(s16(c.step)) / 256.0) * kBaseRate;
            const float level = static_cast<float>(std::min<u16>(c.volume, 64)) / 64.0f * kMusicVoiceGain;
            const bool left_side = channel == 0 || channel == 3;
            v.left.set(level * (left_side ? 1.0f : kStereoCrossfeed), c.restarted ? frames_of(kStartRampMs) : ramp);
            v.right.set(level * (left_side ? kStereoCrossfeed : 1.0f), c.restarted ? frames_of(kStartRampMs) : ramp);
        }
    }

    void trigger_effect(u16 id, float pan) {
        if (id >= kSfxCount) return;   // the original indexes unchecked; the game never does
        const u32 start = kSfxStarts[id];
        const u32 length = std::min<u32>(kSfxLengths[id], static_cast<u32>(bank.size() > start ? bank.size() - start : 0));
        if (length == 0) return;
        Voice* slot = nullptr;
        for (Voice& v : effects) {
            if (v.active && v.effect_id == id) {
                slot = &v;
                ++stats.effects_restarted;
                break;
            }
        }
        if (!slot) {
            for (Voice& v : effects) {
                if (!v.active) {
                    slot = &v;
                    break;
                }
            }
            if (slot) ++stats.effects_started;
        }
        if (!slot) {
            slot = &effects[0];
            for (Voice& v : effects)
                if (v.serial < slot->serial) slot = &v;
            ++stats.effects_stolen;
        }
        ghost(*slot);
        Voice v;
        v.music = false;
        v.data = bank.data() + start;
        v.length = length;
        v.rate = kBaseRate;
        v.active = true;
        v.effect_id = id;
        v.serial = ++serial;
        const float p = spatial ? std::clamp(pan, -1.0f, 1.0f) : 0.0f;
        const auto gains = def::constant_power(p, kEffectVoiceGain * static_cast<float>(std::numbers::sqrt2));
        v.left.jump(0.0f);
        v.right.jump(0.0f);
        v.left.set(gains.left, frames_of(kStartRampMs));
        v.right.set(gains.right, frames_of(kStartRampMs));
        *slot = v;
    }

    // ---- commands and ticks, at their instants ----

    void apply(const Event& e) {
        const Command& c = e.command;
        switch (c.kind) {
        case CommandKind::DeviceInit:
            device = true;
            enabled = true;
            music_path = c.id != 0;
            break;
        case CommandKind::SoundEffect:
            if (device) trigger_effect(c.id, e.pan);
            break;
        case CommandKind::SongBegin:
            ready = false;
            break;
        case CommandKind::SongEnd:
            if (c.id < kSongSlots && modules[c.id]) {
                if (recording.stream) {
                    for (auto& voice : music) voice.active = false;
                    outgoing = std::move(recording);
                    outgoing.gain.set(0, frames_of(kGhostRampMs));
                    recording = {};
                } else {
                    for (Voice& v : music) ghost(v);
                }
                song_slot = c.id;
                if (const auto* track = replacements[c.id])
                    recording.stream = def::MusicStream(*track);
                sequencer.emplace(*modules[c.id]);
                song_loaded = true;
            }
            break;
        case CommandKind::OutputStart:
            if (!device) break;
            armed = true;
            next_boundary = e.at + kAudioBlock;
            gate.set(1.0f, frames_of(kGateRampMs));
            break;
        case CommandKind::OutputToggle:
            enabled = c.id != 0;
            break;
        case CommandKind::OutputReady:
            ready = c.id != 0;
            break;
        }
    }

    // A block boundary of the original's chain (Engine::mix_block): gated off it stops, otherwise it is
    // one tracker tick.
    void boundary() {
        armed = false;
        if (!device || !ready || !enabled) {
            gate.set(0.0f, frames_of(kGateRampMs));
            return;
        }
        armed = true;
        if (music_path && song_loaded) {
            sequencer->tick();
            ++stats.ticks;
            apply_tracker();
            if (recording.stream && !recording.started) {
                recording.started = true;
                recording.gain.set(1, frames_of(kStartRampMs));
                def::PackUsage::record(music_binding(song_slot), def::PackUse::played);
            }
        }
        next_boundary = next_boundary + kAudioBlock;
    }

    // ---- mixing ----

    void mix(float* out, std::size_t frames, double frame_dt) {
        // A voice can stop inside this span, but only a command or tracker
        // boundary between spans can start one. Keep the original mix order.
        if (frames == 0) return;
        std::array<Voice*, kMusicVoices + kEffectVoices + kGhosts> active;
        std::size_t count = 0;
        const auto collect = [&](auto& voices) {
            for (Voice& v : voices)
                if (v.active) active[count++] = &v;
        };
        collect(music);
        collect(effects);
        collect(ghosts);
        const double dt = frame_dt;
        for (std::size_t f = 0; f < frames; ++f) {
            if (gate.settled() && gate.value() == 0.0f) {   // silent: nothing advances, the filter is empty
                out[2 * f] = out[2 * f + 1] = 0.0f;
                for (auto& filter : dc) filter.reset();
                continue;
            }
            float ml = 0, mr = 0, el = 0, er = 0;
            for (std::size_t i = 0; i < count; ++i) {
                Voice& v = *active[i];
                if (!v.active) continue;
                const double advance = v.rate * dt;
                float s = v.interpolate(advance);
                if (!v.loops()) {
                    const double remaining = static_cast<double>(v.length) - v.pos;
                    if (remaining < kEndFadeSamples) s *= static_cast<float>(std::max(0.0, remaining) / kEndFadeSamples);
                }
                const float l = v.left.next() * s, r = v.right.next() * s;
                if (v.music) {
                    if (!recording.stream || v.dying) {
                        ml += l;
                        mr += r;
                    }
                } else {
                    el += l;
                    er += r;
                }
                v.pos += advance;
                if (v.loops()) {
                    const double len = static_cast<double>(v.loop_end - v.loop_start);
                    while (v.pos >= static_cast<double>(v.loop_end)) {
                        v.pos -= len;
                        v.wrapped = true;
                    }
                } else if (v.pos >= static_cast<double>(v.length)) {
                    v.active = false;
                }
                if (v.dying && v.left.settled() && v.right.settled() && v.left.value() == 0.0f && v.right.value() == 0.0f) v.active = false;
            }
            const auto add_recording = [&](Recording& voice) {
                if (!voice.stream || !voice.started) return;
                const auto at = static_cast<std::uint64_t>(voice.frame);
                const auto sample = voice.stream.sample(at, true, static_cast<float>(voice.frame - double(at)));
                voice.frame += voice.stream.track().rate * dt;
                const float gain = voice.gain.next();
                ml += sample.left * gain;
                mr += sample.right * gain;
            };
            add_recording(recording);
            add_recording(outgoing);
            if (outgoing.stream && outgoing.gain.stable(0)) outgoing = {};
            const float mg = music_bus.next(), eg = effects_bus.next(), g = gate.next();
            bool limited = false;
            const float in[2] = {(ml * mg + el * eg) * g, (mr * mg + er * eg) * g};
            for (std::size_t c = 0; c < 2; ++c) {
                const float y = dc[c].process(in[c], dc_r);
                limited |= std::abs(y) > kLimiterKnee;
                out[2 * f + c] = def::limit_sound_sample(y, kLimiterKnee);
            }
            if (limited) ++stats.peak_frames_limited;
        }
        stats.frames += frames;
    }
};

EnhancedEngine::EnhancedEngine(const EngineAssets& assets, u32 sample_rate_hz) : impl_(std::make_unique<Impl>()) {
    if (assets.sample_bank.empty()) throw std::invalid_argument("audio: empty sample bank");
    if (sample_rate_hz < 8000 || sample_rate_hz > 768000) throw std::invalid_argument("audio: device rate out of range");
    Impl& m = *impl_;
    m.rate = sample_rate_hz;
    m.bank.resize(assets.sample_bank.size());
    for (std::size_t i = 0; i < m.bank.size(); ++i) m.bank[i] = static_cast<float>(static_cast<i8>(assets.sample_bank[i])) / 128.0f;
    for (std::size_t i = 0; i < kSongSlots; ++i) {
        if (assets.songs[i].decoded.empty()) continue;
        m.modules[i].emplace(assets.songs[i].decoded);
    }
    m.dc_r = static_cast<float>(1.0 - 2.0 * std::numbers::pi * kDcBlockHz / static_cast<double>(sample_rate_hz));
    m.gate.jump(0.0f);
    m.music_bus.jump(1.0f);
    m.effects_bus.jump(1.0f);
}

EnhancedEngine::~EnhancedEngine() = default;
EnhancedEngine::EnhancedEngine(EnhancedEngine&&) noexcept = default;
EnhancedEngine& EnhancedEngine::operator=(EnhancedEngine&&) noexcept = default;

void EnhancedEngine::submit(LogicalTime at, const Command& command, float pan) {
    Impl& m = *impl_;
    if (at < m.last_submitted) at = m.last_submitted;
    m.last_submitted = at;
    if (at < m.cursor) ++m.stats.late_commands;
    m.events.push_back({at, command, pan});
}

void EnhancedEngine::render(std::span<float> out, LogicalDuration covered) {
    Impl& m = *impl_;
    const std::size_t frames = out.size() / 2;
    if (frames == 0) return;
    if (covered.sec < 0 || covered.sec >= 10 || covered <= LogicalDuration{}) throw std::invalid_argument("audio: render covers 0 < time < 10 s");
    const LogicalTime end = m.cursor + covered;
    const u64 covered_units = units_of(covered);
    const double frame_dt = covered.seconds() / static_cast<double>(frames);

    std::size_t done = 0;
    for (;;) {
        const bool have_event = !m.events.empty();
        const bool have_boundary = m.armed;
        if (!have_event && !have_boundary) break;
        const bool boundary_first = have_boundary && (!have_event || m.next_boundary <= m.events.front().at);
        const LogicalTime at = boundary_first ? m.next_boundary : m.events.front().at;
        if (at >= end) break;
        std::size_t frame = 0;
        if (at > m.cursor) {
            const u64 f = mul_div_ceil(units_of(at - m.cursor), frames, covered_units);
            frame = static_cast<std::size_t>(std::min<u64>(f, frames));
        }
        frame = std::max(frame, done);
        m.mix(out.data() + 2 * done, frame - done, frame_dt);
        done = frame;
        if (boundary_first) {
            m.boundary();
        } else {
            const Impl::Event e = m.events.front();
            m.events.pop_front();
            m.apply(e);
        }
    }
    m.mix(out.data() + 2 * done, frames - done, frame_dt);
    m.cursor = end;
}

LogicalTime EnhancedEngine::time() const { return impl_->cursor; }

void EnhancedEngine::use_music(MusicReplacements tracks) {
    impl_->recording = {};
    impl_->outgoing = {};
    impl_->replacements = tracks;
}
void EnhancedEngine::set_music_gain(float gain) { impl_->music_bus.set(std::clamp(gain, 0.0f, 1.0f), impl_->frames_of(kBusRampMs)); }
void EnhancedEngine::set_effects_gain(float gain) { impl_->effects_bus.set(std::clamp(gain, 0.0f, 1.0f), impl_->frames_of(kBusRampMs)); }
void EnhancedEngine::set_spatial(bool on) { impl_->spatial = on; }
bool EnhancedEngine::running() const { return impl_->armed; }
TrackerView EnhancedEngine::tracker_view() const {
    TrackerView v;
    v.song_loaded = impl_->song_loaded;
    if (impl_->sequencer) v.state = impl_->sequencer->state();
    return v;
}
const EnhancedStats& EnhancedEngine::stats() const { return impl_->stats; }
u32 EnhancedEngine::sample_rate() const { return impl_->rate; }

}  // namespace pre2::audio
