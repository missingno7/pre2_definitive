// The enhanced engine's sequencer against the faithful one, on the twelve shipped songs.
//
// 1. The typed module data (instruments, song length, pattern count) equals what the faithful
//    loader derived.
// 2. Parity: for every song, over two order loops, the faithful Engine and the EnhancedEngine
//    get the same commands at the same logical instants; after every tracker tick the order,
//    row, speed, tick countdown and, per channel, instrument, effect, note, step, volume and
//    volume slide are equal. This is the evidence that notes, tempo and song progression of the
//    enhanced mode are the original's.
// 3. Analysis: which cells the original sequencer plays that a standard ProTracker player would
//    play differently (reported per song and checked against the table in the README).
#include <algorithm>
#include <array>
#include <cstdio>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "audio/enhanced_engine.hpp"
#include "audio/module.hpp"
#include "audio/sequencer.hpp"
#include "data_segment.hpp"
#include "test_util.hpp"

using namespace audio_test;

namespace {

// DATA offsets of the faithful engine (data_segment.cpp).
constexpr unsigned kSongSpeed = 0x0B84, kSongTick = 0x0B85, kOrderPos = 0x0B86, kRow = 0x0B88;
constexpr unsigned kChInstrument = 0x0B9A, kChEffect = 0x0BA2, kChStep = 0x0BAA, kChNote = 0x0BB2, kChVolume = 0x0BBA,
                   kChSlide = 0x0BC2;
constexpr unsigned kInstTable = 0x0BD2, kSongLength = 0x0DC2, kPatternCount = 0x0DC3;

u16 w(std::span<const u8> d, unsigned o) { return static_cast<u16>(d[o] | (d[o + 1] << 8)); }

// The analysis of each song (see the key printed below): ticks over two order loops, orders
// visited, non-empty / all cells played, then the counts of arpeggio, portamento up, down, tone
// portamento, vibrato, 5xy, 6xy, tremolo, 8xx, 9xx, Exy, Exy with y != 0, Fxx >= 20h, decimal Dxx, note without
// instrument, instrument without note, instruments >= 16, then the ticks in which the faithful
// channel 0 was corrupted by the mixer's stray store.
constexpr const char* kExpected[kSongSlots] = {
    /* 0 PRES */ "9253 13 964 2844 | 0 0 16 0 0 0 0 0 0 0 25 25 1 0 0 0 0 | 0",
    /* 1 CODE */ "1549 3 108 524 | 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 | 0",
    /* 2 CARTE */ "2299 3 128 512 | 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 | 0",
    /* 3 PRESENTA */ "8314 13 1047 3072 | 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 | 0",
    /* 4 GLACE */ "11191 17 832 3112 | 0 0 0 0 0 0 0 0 0 0 3 3 0 0 0 0 0 | 456",
    nullptr, nullptr, nullptr, nullptr,
    /* 9 MINES */ "5687 13 1016 2560 | 0 0 0 0 0 0 0 0 0 0 1 1 0 0 0 0 0 | 0",
    /* 10 MYSTERY */ "14487 13 1172 2284 | 0 3 0 0 0 0 0 0 220 0 1 1 0 0 0 0 0 | 3333",
    nullptr, nullptr,
    /* 13 MONSTER */ "6077 10 1034 2560 | 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 | 0",
    /* 14 FINAL */ "15283 22 1906 5584 | 2 20 1 0 2 0 0 0 0 0 5 5 0 0 0 15 0 | 0",
    /* 15 BRAVO */ "3357 6 492 1408 | 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 | 0",
    /* 16 KOOL */ "10795 15 1114 3104 | 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 | 0",
    /* 17 BOULA */ "62609 129 898 1820 | 0 0 0 0 0 0 0 0 0 0 47 47 0 0 0 0 0 | 0",
};

constexpr u32 kRate = 24000;
constexpr std::size_t kChunkFrames = 479;   // one tracker tick: the engine's frame period is 19992 us / 479

// The faithful mixer has a stray store: when a looping sample wraps it writes (loop length + loop
// start) at ChannelEnd + 16 * instrument, i.e. beyond the ChannelEnd array. For the zero-based
// instruments 1, 2 and 3 that lands on channel 0's ChannelEffect, ChannelNote and
// ChannelVolumeSlide (instruments 4 and up hit the length words of the instrument table). A
// corrupted slide then clamps channel 0's volume. That is a defect of the original's mixer leaking
// into its sequencer; the enhanced mixer has no such store, so the enhanced channel 0 volume, slide, note
// and effect are compared strictly only for songs in which instruments 1..3 never loop, and
// counted otherwise (`ch0_diverged`).
bool compare_tick(const Engine& f, const EnhancedEngine& e, const char* name, long k, bool strict_channel0, long& ch0_diverged) {
    const core::DataSegment segment(f);
    const std::span<const u8> d = segment.bytes;
    const TrackerView v = e.tracker_view();
    const SequencerState& s = v.state;
    auto fail = [&](const char* what, unsigned a, unsigned b) {
        std::printf("FAIL %s tick %ld: %s faithful %u enhanced %u\n", name, k, what, a, b);
        return false;
    };
    if (d[kSongSpeed] != s.speed) return fail("speed", d[kSongSpeed], s.speed);
    if (d[kSongTick] != s.tick_count) return fail("tick", d[kSongTick], s.tick_count);
    if (w(d, kOrderPos) != s.order) return fail("order", w(d, kOrderPos), s.order);
    if (w(d, kRow) != s.row) return fail("row", w(d, kRow), s.row);
    for (unsigned ch = 0; ch < 4; ++ch) {
        const SequencerChannel& c = s.channels[ch];
        if (w(d, kChInstrument + 2 * ch) != c.instrument) return fail("instrument", w(d, kChInstrument + 2 * ch), c.instrument);
        if (w(d, kChStep + 2 * ch) != c.step) return fail("step", w(d, kChStep + 2 * ch), c.step);
        if (ch == 0 && !strict_channel0) {
            if (w(d, kChEffect) != c.effect || w(d, kChNote) != c.note || w(d, kChVolume) != c.volume || w(d, kChSlide) != c.volume_slide)
                ++ch0_diverged;
            continue;
        }
        if (w(d, kChEffect + 2 * ch) != c.effect) return fail("effect", w(d, kChEffect + 2 * ch), c.effect);
        if (w(d, kChNote + 2 * ch) != c.note) return fail("note", w(d, kChNote + 2 * ch), c.note);
        if (w(d, kChVolume + 2 * ch) != c.volume) return fail("volume", w(d, kChVolume + 2 * ch), c.volume);
        if (w(d, kChSlide + 2 * ch) != c.volume_slide) return fail("slide", w(d, kChSlide + 2 * ch), c.volume_slide);
    }
    return true;
}

// What the original plays that a standard ProTracker player plays differently.
struct Diff {
    long cells = 0, nonempty = 0;
    long arpeggio = 0, porta_up = 0, porta_down = 0, tone_porta = 0, vibrato = 0, tone_porta_vslide = 0, vibrato_vslide = 0;
    long tremolo = 0, e8_pan = 0, sample_offset = 0, extended = 0;
    long vol_slide = 0;          // same command, different amount (every tick incl. the last: speed vs speed - 1 steps)
    long ext_active = 0;         // Exy with y != 0 (E00 and E90 do nothing in a standard player)
    long tempo_f = 0;            // F >= 20h: a BPM in a standard player, a speed here
    std::vector<int> tempo_values;
    long f_zero = 0;
    long break_bcd = 0;          // D with a high nibble: decimal row in a standard player, binary here
    long note_only = 0;          // a note without an instrument: a standard player restarts the sample
    long inst_only = 0;          // an instrument without a note: the original restarts, a standard player only sets the volume
    long inst_ge16 = 0;          // instrument 16..31: the original plays it as number & 15
    long jumps = 0, breaks = 0;   // Bxx / Dxx (same in both, listed for completeness)
    std::array<long, 16> ext_kind{};   // Exy by x
};

Diff analyse(const Module& m, std::span<const u8> decoded, std::set<int>& orders_played, int& loops, long& ticks) {
    Sequencer seq(m);
    Diff d;
    std::set<std::tuple<int, int, int>> seen;
    u16 prev_order = 0;
    loops = 0;
    ticks = 0;
    while (loops < 2 && ticks < 400000) {
        const bool row = seq.tick();
        ++ticks;
        if (row) {
            const int p = seq.processed_pattern(), r = seq.processed_row();
            orders_played.insert(seq.state().order);
            if (p < m.pattern_count() && r < 64) {
                for (int ch = 0; ch < 4; ++ch) {
                    if (!seen.insert({p, r, ch}).second) continue;
                    const std::size_t at = m.pattern_data_offset() + static_cast<std::size_t>(p) * 1024 + static_cast<std::size_t>(r) * 16 + static_cast<std::size_t>(ch) * 4;
                    if (at + 4 > decoded.size()) continue;
                    const u8 b0 = decoded[at], b1 = decoded[at + 1], b2 = decoded[at + 2], b3 = decoded[at + 3];
                    const unsigned period = static_cast<unsigned>(((b0 & 0xF) << 8) | b1);
                    const unsigned inst = static_cast<unsigned>((b0 & 0xF0) | (b2 >> 4));
                    const unsigned eff = b2 & 0xF;
                    ++d.cells;
                    if ((b0 | b1 | b2 | b3) == 0) continue;
                    ++d.nonempty;
                    switch (eff) {
                        case 0: d.arpeggio += b3 != 0; break;
                        case 1: ++d.porta_up; break;
                        case 2: ++d.porta_down; break;
                        case 3: ++d.tone_porta; break;
                        case 4: ++d.vibrato; break;
                        case 5: ++d.tone_porta_vslide; break;
                        case 6: ++d.vibrato_vslide; break;
                        case 7: ++d.tremolo; break;
                        case 8: d.e8_pan += b3 != 0; break;
                        case 9: ++d.sample_offset; break;
                        case 0xA: d.vol_slide += b3 != 0; break;
                        case 0xB: ++d.jumps; break;
                        case 0xD:
                            ++d.breaks;
                            d.break_bcd += (b3 >> 4) != 0;
                            break;
                        case 0xE:
                            ++d.extended;
                            ++d.ext_kind[b3 >> 4];
                            d.ext_active += (b3 & 0xF) != 0;
                            break;
                        case 0xF:
                            d.tempo_f += b3 >= 0x20;
                            if (b3 >= 0x20) d.tempo_values.push_back(b3);
                            d.f_zero += b3 == 0;
                            break;
                        default: break;
                    }
                    if (period != 0 && inst == 0 && eff != 3 && eff != 5) ++d.note_only;
                    if (period == 0 && inst != 0) ++d.inst_only;
                    if (inst >= 16) ++d.inst_ge16;
                }
            }
        }
        if (seq.state().order < prev_order) ++loops;
        prev_order = seq.state().order;
    }
    return d;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: audio_enhanced_sequencer <game data dir>\n");
        return 2;
    }
    GameAudio g;
    load_game_audio(argv[1], g);
    std::vector<float> buf(kChunkFrames * 2);
    const LogicalDuration half = LogicalDuration::from_units((kAudioBlock.sec * kUnitsPerSecond + kAudioBlock.frac) / 2);

    std::printf("%-13s %6s %5s %4s %7s |\n", "song", "ticks", "orders", "loops", "cells");
    for (std::size_t slot = 0; slot < kSongSlots; ++slot) {
        if (!kSongFiles[slot]) continue;
        const char* name = kSongFiles[slot];
        const std::vector<u8>& decoded = g.songs[slot];

        Engine f(g.assets);
        EnhancedEngine e(g.assets, kRate);
        auto both = [&](const Command& c) {
            f.apply(c);
            e.submit(LogicalTime{}, c);
        };
        both(Command::device_init(true));
        for (const Command& c : start_song(static_cast<u16>(slot))) both(c);

        // 1. the typed module equals the faithful loader's derivation
        {
            const Module m(decoded);
            const core::DataSegment segment(f);
            const std::span<const u8> d = segment.bytes;
            CHECK(m.song_length() == d[kSongLength], "%s song length", name);
            CHECK(m.pattern_count() == d[kPatternCount], "%s pattern count", name);
            for (std::size_t i = 0; i < m.instrument_count(); ++i) {
                const ModuleInstrument& in = m.instrument(i);
                const unsigned o = kInstTable + static_cast<unsigned>(i) * 16;
                CHECK(in.length == w(d, o) && in.volume == w(d, o + 2) && in.loop_start == w(d, o + 4) && in.loop_length == w(d, o + 6),
                      "%s instrument %zu: %u %u %u %u vs %u %u %u %u", name, i, in.length, in.volume, in.loop_start, in.loop_length,
                      w(d, o), w(d, o + 2), w(d, o + 4), w(d, o + 6));
            }
        }

        // 2. parity over two order loops
        bool strict0 = true;
        {
            const Module m(decoded);
            for (std::size_t i = 1; i <= 3 && i < m.instrument_count(); ++i) strict0 = strict0 && m.instrument(i).loop_length <= 2;
        }
        e.render(std::span<float>(buf.data(), 2 * 240), half);
        long k = 0, ch0_diverged = 0;
        int loops = 0;
        u16 prev_order = 0;
        bool ok = true;
        while (loops < 2 && k < 400000 && ok) {
            f.mix_block();
            e.render(buf, kAudioBlock);
            ++k;
            ok = compare_tick(f, e, name, k, strict0, ch0_diverged);
            const u16 order = f.state().song.order;
            if (order < prev_order) ++loops;
            prev_order = order;
        }
        CHECK(ok, "%s: sequencer diverged", name);
        CHECK(e.stats().ticks == static_cast<u64>(k), "%s: %llu ticks vs %ld", name, static_cast<unsigned long long>(e.stats().ticks), k);
        for (float x : buf) CHECK(std::isfinite(x) && std::fabs(x) <= 1.0f, "%s: sample %f", name, static_cast<double>(x));

        // 3. analysis
        const Module m(decoded);
        std::set<int> orders;
        int aloops = 0;
        long aticks = 0;
        const Diff d = analyse(m, decoded, orders, aloops, aticks);
        CHECK(aticks == k, "%s: analysis ran %ld ticks, parity %ld", name, aticks, k);
        std::printf("%-13s %6ld %5zu %4d %3ld/%-4ld| strict ch0 %s, faithful ch0 corrupted in %ld ticks\n", name, k, orders.size(), aloops,
                    d.nonempty, d.cells, strict0 ? "yes" : "no ", ch0_diverged);
        std::printf("    differ: arp %ld  porta up/down %ld/%ld  tone %ld  vibrato %ld  5/6 %ld/%ld  tremolo %ld  8xx %ld  9xx %ld  Exy %ld (active %ld) [",
                    d.arpeggio, d.porta_up, d.porta_down, d.tone_porta, d.vibrato, d.tone_porta_vslide, d.vibrato_vslide, d.tremolo, d.e8_pan,
                    d.sample_offset, d.extended, d.ext_active);
        for (std::size_t x = 0; x < 16; ++x)
            if (d.ext_kind[x]) std::printf(" E%zx:%ld", x, d.ext_kind[x]);
        std::printf(" ]  F>=20 %ld", d.tempo_f);
        for (int v : d.tempo_values) std::printf(" (F%02X)", v);
        std::printf("  F00 %ld  Dbcd %ld  Axy %ld  note-only %ld  inst-only %ld  inst>=16 %ld  (Bxx %ld Dxx %ld)\n", d.f_zero, d.break_bcd,
                    d.vol_slide, d.note_only, d.inst_only, d.inst_ge16, d.jumps, d.breaks);
        // The regression key of this song (see kExpected).
        char key[400];
        std::snprintf(key, sizeof key, "%ld %zu %ld %ld | %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld | %ld", k, orders.size(),
                      d.nonempty, d.cells, d.arpeggio, d.porta_up, d.porta_down, d.tone_porta, d.vibrato, d.tone_porta_vslide, d.vibrato_vslide,
                      d.tremolo, d.e8_pan, d.sample_offset, d.extended, d.ext_active, d.tempo_f, d.break_bcd, d.note_only, d.inst_only, d.inst_ge16,
                      ch0_diverged);
        std::printf("    key: %s\n", key);
        CHECK(kExpected[slot] != nullptr && std::string(key) == kExpected[slot], "%s: analysis key changed:\n   %s\n   %s", name, key,
              kExpected[slot] ? kExpected[slot] : "(none)");
    }
    std::printf("audio_enhanced_sequencer: %s\n", g_failures ? "FAILED" : "ok");
    return g_failures ? 1 : 0;
}
