#include "audio/enhanced_engine.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <numbers>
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

constexpr int kKernelHalf = 8;               // taps per side at unity ratio
constexpr int kKernelRes = 256;              // table entries per source sample
constexpr double kKernelCutoff = 0.95;       // of the source Nyquist rate
constexpr double kKernelBeta = 8.0;          // Kaiser window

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

// ---- the interpolation kernel ---------------------------------------------------------------------

double bessel_i0(double x) {
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 60; ++k) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
    }
    return sum;
}

// h(x) for 0 <= x < kKernelHalf, tabulated at 1/kKernelRes steps (+2 entries of padding).
const std::vector<float>& kernel_table() {
    static const std::vector<float> table = [] {
        std::vector<float> t(static_cast<std::size_t>(kKernelHalf) * kKernelRes + 2, 0.0f);
        const double i0b = bessel_i0(kKernelBeta);
        for (std::size_t i = 0; i < t.size(); ++i) {
            const double x = static_cast<double>(i) / kKernelRes;
            if (x >= kKernelHalf) continue;
            const double u = x / kKernelHalf;
            const double window = bessel_i0(kKernelBeta * std::sqrt(1.0 - u * u)) / i0b;
            const double px = std::numbers::pi * kKernelCutoff * x;
            const double sinc = x == 0.0 ? 1.0 : std::sin(px) / px;
            t[i] = static_cast<float>(kKernelCutoff * sinc * window);
        }
        return t;
    }();
    return table;
}

// The kernel at unity ratio as polyphase rows: row r holds the 2 * kKernelHalf weights for a
// fractional position r / kPhases, normalised to sum 1 (so a constant signal stays constant).
constexpr std::size_t kPhases = 256;
constexpr std::size_t kTaps = 2 * kKernelHalf;

const std::vector<float>& polyphase_rows() {
    static const std::vector<float> rows = [] {
        const std::vector<float>& t = kernel_table();
        std::vector<float> r((kPhases + 1) * kTaps, 0.0f);
        for (std::size_t p = 0; p <= kPhases; ++p) {
            const double frac = static_cast<double>(p) / static_cast<double>(kPhases);
            double sum = 0.0;
            for (std::size_t j = 0; j < kTaps; ++j) {
                const double x = std::fabs(static_cast<double>(j) - (kKernelHalf - 1) - frac);
                const double fi = x * kKernelRes;
                const auto k = static_cast<std::size_t>(fi);
                const double w = static_cast<double>(t[k]) + (static_cast<double>(t[k + 1]) - static_cast<double>(t[k])) * (fi - static_cast<double>(k));
                r[p * kTaps + j] = static_cast<float>(w);
                sum += w;
            }
            for (std::size_t j = 0; j < kTaps; ++j) r[p * kTaps + j] = static_cast<float>(static_cast<double>(r[p * kTaps + j]) / sum);
        }
        return r;
    }();
    return rows;
}

// ---- gain ramps ----------------------------------------------------------------------------------

struct Ramp {
    float cur = 0.0f, target = 0.0f, step = 0.0f;
    void jump(float v) { cur = target = v; step = 0.0f; }
    void set(float t, std::size_t frames) {
        target = t;
        if (frames == 0 || t == cur) {
            cur = t;
            step = 0.0f;
        } else {
            step = (t - cur) / static_cast<float>(frames);
        }
    }
    bool settled() const { return cur == target; }
    float next() {
        if (cur != target) {
            cur += step;
            if ((step > 0.0f && cur >= target) || (step < 0.0f && cur <= target)) {
                cur = target;
                step = 0.0f;
            }
        }
        return cur;
    }
};

float soft_limit(float x, bool& limited) {
    const float a = std::fabs(x);
    if (a <= kLimiterKnee) return x;
    limited = true;
    const float room = 1.0f - kLimiterKnee;
    const float y = kLimiterKnee + room * std::tanh((a - kLimiterKnee) / room);
    return x < 0.0f ? -y : y;
}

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
    Ramp left, right;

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

    // The common case (the device rate is at least the voice's rate): the polyphase rows, with
    // a direct read when every tap lies inside the data.
    float interpolate_unity() const {
        const std::vector<float>& rows = polyphase_rows();
        const long i0 = static_cast<long>(std::floor(pos));
        const double fp = (pos - static_cast<double>(i0)) * static_cast<double>(kPhases);
        const auto r = std::min<std::size_t>(static_cast<std::size_t>(fp), kPhases - 1);
        const float fr = static_cast<float>(fp - static_cast<double>(r));
        const float* a = &rows[r * kTaps];
        const float* b = a + kTaps;
        const long first = i0 - (kKernelHalf - 1);
        const long limit = static_cast<long>(loops() ? loop_end : length);
        float sum = 0.0f;
        if (first >= 0 && first + static_cast<long>(kTaps) <= limit) {
            const float* d = data + first;
            for (std::size_t j = 0; j < kTaps; ++j) sum += (a[j] + (b[j] - a[j]) * fr) * d[j];
        } else {
            for (std::size_t j = 0; j < kTaps; ++j) sum += (a[j] + (b[j] - a[j]) * fr) * fetch(first + static_cast<long>(j));
        }
        return sum;
    }

    // The band-limited value at `pos`; `ratio` is source samples per output frame (> 1 widens the
    // kernel so the output stays alias-free when the device rate is below the voice's rate).
    float interpolate(double ratio) const {
        if (ratio <= 1.0) return interpolate_unity();
        const std::vector<float>& t = kernel_table();
        const double scale = std::max(1.0, ratio);
        const long half = static_cast<long>(std::ceil(kKernelHalf * scale));
        const long i0 = static_cast<long>(std::floor(pos));
        const double inv = 1.0 / scale;
        float sum = 0.0f, wsum = 0.0f;
        for (long n = i0 - half + 1; n <= i0 + half; ++n) {
            const double x = std::fabs(static_cast<double>(n) - pos) * inv;
            if (x >= kKernelHalf) continue;
            const double fi = x * kKernelRes;
            const auto k = static_cast<std::size_t>(fi);
            const float fr = static_cast<float>(fi - static_cast<double>(k));
            const float w = t[k] + (t[k + 1] - t[k]) * fr;
            sum += w * fetch(n);
            wsum += w;
        }
        return wsum > 0.0f ? sum / wsum : 0.0f;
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

    Ramp gate, music_bus, effects_bus;
    float dc_x[2] = {0, 0}, dc_y[2] = {0, 0}, dc_r = 1.0f;   // the DC blocker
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
                v = Voice{};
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
        const float theta = (p + 1.0f) * static_cast<float>(std::numbers::pi) / 4.0f;
        const float g = kEffectVoiceGain * static_cast<float>(std::numbers::sqrt2);
        v.left.jump(0.0f);
        v.right.jump(0.0f);
        v.left.set(g * std::cos(theta), frames_of(kStartRampMs));
        v.right.set(g * std::sin(theta), frames_of(kStartRampMs));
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
                for (Voice& v : music) ghost(v);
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
            if (gate.settled() && gate.cur == 0.0f) {   // silent: nothing advances, the filter is empty
                out[2 * f] = out[2 * f + 1] = 0.0f;
                dc_x[0] = dc_x[1] = dc_y[0] = dc_y[1] = 0.0f;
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
                    ml += l;
                    mr += r;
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
                if (v.dying && v.left.settled() && v.right.settled() && v.left.cur == 0.0f && v.right.cur == 0.0f) v.active = false;
            }
            const float mg = music_bus.next(), eg = effects_bus.next(), g = gate.next();
            bool limited = false;
            const float in[2] = {(ml * mg + el * eg) * g, (mr * mg + er * eg) * g};
            for (std::size_t c = 0; c < 2; ++c) {
                const float y = in[c] - dc_x[c] + dc_r * dc_y[c];
                dc_x[c] = in[c];
                dc_y[c] = y;
                out[2 * f + c] = soft_limit(y, limited);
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
