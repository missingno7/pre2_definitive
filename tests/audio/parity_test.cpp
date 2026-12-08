// Byte-for-byte parity of pre2-audio against the reconstruction's own engine
// (pre2_recon native/audio*.c, compiled unmodified): every song for several thousand blocks
// including order wrap, effect triggers, song changes during effects, F3 toggles, /B, command
// gating and the block-chain lifecycle. Compared at every block: the published PCM, its
// nominal timestamp, the chain state and the whole private DATA arena; module and effect-bank
// images after every load.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include "audio/core/audio_core.h"
#include "audio/engine.hpp"
#include "ref_shim.h"
extern "C" {
#include "sqz.h"
}

using namespace pre2;
using namespace pre2::audio;

namespace {

int g_failures = 0;
#define CHECK(cond, ...)                                              \
    do {                                                              \
        if (!(cond)) {                                                \
            ++g_failures;                                             \
            std::printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond); \
            std::printf(__VA_ARGS__);                                 \
            std::printf("\n");                                        \
            throw Abort{};                                            \
        }                                                             \
    } while (0)
struct Abort {};

std::string g_dir;

std::vector<u8> read_file(const std::string& name) {
    std::ifstream f(g_dir + "/" + name, std::ios::binary);
    if (!f) { std::printf("cannot read %s/%s\n", g_dir.c_str(), name.c_str()); std::exit(2); }
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

struct Assets {
    std::vector<u8> bank;
    std::array<std::vector<u8>, kSongSlots> decoded, packed;
    EngineAssets view(bool with_packed = true) const {
        EngineAssets a;
        a.sample_bank = bank;
        for (int i = 0; i < kSongSlots; ++i) {
            a.songs[static_cast<std::size_t>(i)].decoded = decoded[static_cast<std::size_t>(i)];
            if (with_packed) a.songs[static_cast<std::size_t>(i)].packed = packed[static_cast<std::size_t>(i)];
        }
        return a;
    }
};

std::vector<u8> decode(const std::vector<u8>& packed) {
    u8* out = nullptr;
    std::size_t n = 0;
    if (sqz_decode(packed.data(), packed.size(), &out, &n)) { std::printf("sqz_decode failed\n"); std::exit(2); }
    std::vector<u8> v(out, out + n);
    std::free(out);
    return v;
}

Assets load_assets() {
    Assets a;
    a.bank = decode(read_file("SAMPLE.SQZ"));
    for (int i = 0; i < kSongSlots; ++i) {
        if (!kSongFiles[static_cast<std::size_t>(i)]) continue;
        a.packed[static_cast<std::size_t>(i)] = read_file(kSongFiles[static_cast<std::size_t>(i)]);
        a.decoded[static_cast<std::size_t>(i)] = decode(a.packed[static_cast<std::size_t>(i)]);
    }
    return a;
}

// Where the reference captured each module's tail (end of the last sample), from the reference
// game's own loader (SONG_END tail_offset). The engine derives the same offsets itself.
u32 ref_tail_offset(unsigned slot) {
    switch (slot) {
    case 0: return 0xbdc4; case 1: return 0x1f4c; case 2: return 0x1a08; case 3: return 0x103e0;
    case 4: return 0xa8dc; case 9: return 0x976c; case 10: return 0xb936; case 13: return 0x9604;
    case 14: return 0xd8dc; case 15: return 0x830c; case 16: return 0xaa3c; case 17: return 0x83aa;
    default: return 0;
    }
}
constexpr u32 kDeviceTailOffset = 0xed60;   // sum of the eleven effect lengths
constexpr u8 kDeviceTail[16] = {5, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20};
constexpr std::uint64_t kBlockNs = 168ull * 119000ull;

// The engine under test and the reference, driven in lock step.
class Pair {
public:
    explicit Pair(const Assets& a, bool with_packed = true) : eng_(a.view(with_packed)) {
        ref_ = ref_create(g_dir.c_str(), &Pair::on_pcm, this);
        CHECK(ref_, "ref_create");
        compare_images();
    }
    ~Pair() { ref_destroy(ref_); }
    Pair(const Pair&) = delete;
    Pair& operator=(const Pair&) = delete;

    Engine& engine() { return eng_; }
    std::uint64_t blocks() const { return blocks_; }

    // Sends one command to both. `tail` is used for both when given, else the reference
    // constants (engine defaults) are given to the reference explicitly.
    void cmd(CommandKind k, unsigned id, std::optional<Tail> tail = std::nullopt, bool expect_ok = true) {
        Command c{k, static_cast<u16>(id), tail};
        u32 off = 0;
        const u8* rt = nullptr;
        Tail dflt{};
        if (k == CommandKind::SongEnd) {
            off = ref_tail_offset(id);
            if (id < kSongSlots) std::memcpy(dflt.data(), ac_ref_song_tail[id], 16);
            rt = tail ? tail->data() : dflt.data();
            if (!off) rt = nullptr;
        } else if (k == CommandKind::DeviceInit) {
            off = kDeviceTailOffset;
            rt = tail ? tail->data() : kDeviceTail;
        }
        pub_.clear();
        const int rs = ref_command(ref_, static_cast<unsigned>(k), id, off, rt, now_);
        const CommandResult r = eng_.apply(c);
        CHECK(r.accepted == (rs == 0), "accept mismatch kind %u id %u: %d vs ref %d", static_cast<unsigned>(k), id, r.accepted, rs);
        CHECK(r.accepted == expect_ok, "unexpected acceptance for kind %u id %u", static_cast<unsigned>(k), id);
        CHECK(pub_.size() == (r.block ? 1u : 0u), "publication count after command kind %u: ref %zu engine %d", static_cast<unsigned>(k), pub_.size(), r.block ? 1 : 0);
        if (r.block) {
            CHECK(std::memcmp(pub_[0].pcm.data(), r.block->data(), kBlockSamples) == 0, "OutputStart block differs");
            CHECK(pub_[0].t == now_, "OutputStart timestamp");
        }
        compare_state();
        if (k == CommandKind::SongEnd || k == CommandKind::DeviceInit) compare_images();
    }

    // A block boundary on both. Returns false when no chain was pending.
    bool block() {
        const std::uint64_t dl = ref_deadline(ref_);
        CHECK((dl != UINT64_MAX) == eng_.block_chain_armed(), "chain armed: ref %d engine %d", dl != UINT64_MAX, eng_.block_chain_armed());
        if (dl == UINT64_MAX) { CHECK(!eng_.mix_block().has_value(), "engine published without a chain"); return false; }
        CHECK(dl == last_pub_t_ + kBlockNs, "deadline %llu is not the nominal chain %llu", (unsigned long long)dl, (unsigned long long)(last_pub_t_ + kBlockNs));
        now_ = dl;
        pub_.clear();
        ref_complete(ref_);
        const std::optional<PcmBlock> b = eng_.mix_block();
        CHECK(pub_.size() == (b ? 1u : 0u), "publication count at boundary: ref %zu engine %d", pub_.size(), b ? 1 : 0);
        if (b) {
            if (std::memcmp(pub_[0].pcm.data(), b->data(), kBlockSamples) != 0) {
                int k = 0;
                while (pub_[0].pcm[static_cast<std::size_t>(k)] == (*b)[static_cast<std::size_t>(k)]) ++k;
                CHECK(false, "block %llu byte %d: ref %02x engine %02x", (unsigned long long)blocks_, k, pub_[0].pcm[static_cast<std::size_t>(k)], (*b)[static_cast<std::size_t>(k)]);
            }
            CHECK(pub_[0].t == dl, "timestamp");
            ++blocks_;
        } else {
            CHECK(ref_deadline(ref_) == UINT64_MAX && !eng_.block_chain_armed(), "chain should have stopped");
        }
        compare_state();
        return true;
    }

    u16 order() const { return rd16(0x0B86); }
    u16 row() const { return rd16(0x0B88); }

    void compare_images() {
        const Engine::DebugView v = eng_.debug_view();
        CHECK(std::memcmp(v.module.data(), ref_module(ref_), v.module.size()) == 0, "module image differs (first diff at %zu)", first_diff(v.module.data(), ref_module(ref_), v.module.size()));
        CHECK(std::memcmp(v.sample.data(), ref_sample(ref_), v.sample.size()) == 0, "sample image differs (first diff at %zu)", first_diff(v.sample.data(), ref_sample(ref_), v.sample.size()));
    }
    void compare_state() {
        const Engine::DebugView v = eng_.debug_view();
        CHECK(std::memcmp(v.data.data(), ref_data(ref_), v.data.size()) == 0, "DATA arena differs at %04zx", first_diff(v.data.data(), ref_data(ref_), v.data.size()));
    }

    void set_now(std::uint64_t t) { now_ = t; }
    std::uint64_t now() const { return now_; }

private:
    struct Pub { std::uint64_t t; std::array<u8, kBlockSamples> pcm; };
    static std::size_t first_diff(const u8* a, const u8* b, std::size_t n) {
        std::size_t i = 0;
        while (i < n && a[i] == b[i]) ++i;
        return i;
    }
    u16 rd16(std::size_t off) const {
        const auto d = eng_.debug_view().data;
        return static_cast<u16>(d[off] | d[off + 1] << 8);
    }
    static void on_pcm(void* user, std::uint64_t t, const u8* pcm) {
        auto* self = static_cast<Pair*>(user);
        Pub p{t, {}};
        std::memcpy(p.pcm.data(), pcm, kBlockSamples);
        self->pub_.push_back(p);
        self->last_pub_t_ = t;
    }

    Engine eng_;
    RefAudio* ref_ = nullptr;
    std::vector<Pub> pub_;
    std::uint64_t now_ = 0, last_pub_t_ = 0, blocks_ = 0;
};

// The game's own sequences (system.c), as commands.
struct Game {
    Pair& p;
    bool sound_on = true;   // SoundState bit 0
    bool music = true;
    void init_devices() { p.cmd(CommandKind::DeviceInit, music ? 1 : 0); }
    void activate(unsigned slot, bool rebuild = true) {   // ActivateResourceSlot
        if (rebuild) {
            p.cmd(CommandKind::SongBegin, slot);
            p.cmd(CommandKind::SongEnd, slot);
        }
        if (sound_on) p.cmd(CommandKind::OutputStart, 0);   // resource_sound_update
        p.cmd(CommandKind::OutputReady, 1);
    }
    void f3() {   // KeyboardIsr F3
        sound_on = !sound_on;
        p.cmd(CommandKind::OutputToggle, sound_on ? 1 : 0);
        if (sound_on) p.cmd(CommandKind::OutputStart, 0);
    }
    void sfx(unsigned id) { p.cmd(CommandKind::SoundEffect, id); }
};

constexpr unsigned kSlots[] = {0, 1, 2, 3, 4, 9, 10, 13, 14, 15, 16, 17};

void test_song(const Assets& a, unsigned slot, std::uint64_t& total) {
    Pair p(a);
    Game g{p};
    g.init_devices();
    g.activate(slot);
    // clean: the full order list, two loops (the original's order==SongLength extra entry too)
    unsigned loops = 0, blocks = 0;
    u16 prev = p.order();
    std::vector<bool> seen(256, false);
    while (blocks < 120000 && loops < 2) {
        seen[static_cast<u8>(p.order())] = true;
        CHECK(p.block(), "chain stopped");
        ++blocks;
        if (p.order() < prev) ++loops;
        prev = p.order();
    }
    CHECK(loops >= 2, "slot %u did not loop in %u blocks", slot, blocks);
    const unsigned clean = blocks;

    // stress: effects at every phase, identical retriggers, F3 off/on, song change during an
    // effect, odd/out-of-range effect numbers.
    const unsigned next_slot = kSlots[(slot + 5) % 12];
    for (unsigned i = 0; i < 2000; ++i) {
        if (i % 31 == 0) { g.sfx(i % 11); g.sfx(i % 11); g.sfx((i + 3) % 11); }
        if (i % 137 == 0) g.f3();
        if (i % 137 == 3) g.f3();
        if (i == 700) { g.sfx(11); g.sfx(255); g.sfx(0x4001); g.sfx(0xFFFF); }
        if (i == 999) { g.sfx(7); g.activate(next_slot); }
        if (i == 1500) { g.sfx(2); g.activate(slot); }
        p.block();
    }
    total += p.blocks();
    std::printf("slot %2u: %u clean blocks (%u loops), %llu blocks in total, byte-equal\n", slot, clean, loops, (unsigned long long)p.blocks());
}

void test_slash_b(const Assets& a, std::uint64_t& total) {
    // /B: the music path is off, no module is rebuilt, readiness is still set, effects play.
    Pair p(a);
    Game g{p};
    g.music = false;
    g.init_devices();
    g.activate(0, false);
    for (unsigned i = 0; i < 1000; ++i) {
        if (i % 17 == 0) { g.sfx(i % 11); g.sfx(i % 11); }
        if (i == 400) g.f3();
        if (i == 403) g.f3();
        p.block();
    }
    total += p.blocks();
    std::printf("/B: %llu blocks, effects only, byte-equal\n", (unsigned long long)p.blocks());
}

void test_gating(const Assets& a) {
    Pair p(a);
    // before the device exists everything but the flags is inert
    p.cmd(CommandKind::SoundEffect, 3);
    p.cmd(CommandKind::OutputStart, 0);
    CHECK(!p.engine().block_chain_armed(), "armed without device");
    p.cmd(CommandKind::SongEnd, 5, std::nullopt, false);     // slot without music
    p.cmd(CommandKind::SongEnd, 18, std::nullopt, false);    // out of range
    p.cmd(CommandKind::SongEnd, 200, std::nullopt, false);
    p.cmd(static_cast<CommandKind>(99), 0, std::nullopt, false);
    p.cmd(static_cast<CommandKind>(0), 0, std::nullopt, false);
    Game g{p};
    g.init_devices();
    p.cmd(CommandKind::SongBegin, 4);
    p.cmd(CommandKind::SongEnd, 4);
    // started, but not ready: the stale block is published, then the chain stops
    p.cmd(CommandKind::OutputStart, 0);
    CHECK(p.engine().block_chain_armed(), "not armed after start");
    CHECK(p.block(), "no chain");
    CHECK(!p.engine().block_chain_armed(), "chain should stop while not ready");
    CHECK(!p.block(), "stopped chain ticked");
    // readiness alone does not restart it; an OutputStart does
    p.cmd(CommandKind::OutputReady, 1);
    CHECK(!p.engine().block_chain_armed(), "readiness restarted the chain");
    p.cmd(CommandKind::OutputStart, 0);
    for (int i = 0; i < 300; ++i) p.block();
    // F3 off: the chain stops at the next boundary; on without start does not restart it
    p.cmd(CommandKind::OutputToggle, 0);
    p.block();
    CHECK(!p.engine().block_chain_armed(), "F3 off should stop the chain");
    p.cmd(CommandKind::SoundEffect, 1);
    p.cmd(CommandKind::OutputToggle, 1);
    CHECK(!p.engine().block_chain_armed(), "toggle on restarted the chain");
    p.cmd(CommandKind::OutputStart, 0);
    for (int i = 0; i < 100; ++i) p.block();
    // song change: begin clears readiness, the running chain stops at its next boundary
    p.cmd(CommandKind::SongBegin, 9);
    p.block();
    CHECK(!p.engine().block_chain_armed(), "SongBegin should gate the chain");
    p.cmd(CommandKind::SongEnd, 9);
    p.cmd(CommandKind::OutputStart, 0);
    p.cmd(CommandKind::OutputReady, 1);
    for (int i = 0; i < 100; ++i) p.block();
    // OutputStart while a block is pending restarts the clock from now
    p.set_now(p.now() + 5000000);
    p.cmd(CommandKind::OutputStart, 0);
    for (int i = 0; i < 10; ++i) p.block();
    std::printf("gating and lifecycle: byte-equal\n");
}

// The loader's stale padding is an input: an explicit tail overrides the reference constants.
// Values: clean-boot tails (differing from the engine's defaults for slots 1, 2, 9, 17) and
// later loads of the reference's full game run (slot 3's variants, slot 4's).
void test_tail_override(const Assets& a) {
    struct T { unsigned slot; Tail t; };
    const T cases[] = {
        {1, {0x00, 0x00, 0x00, 0x00, 0x3f, 0x5c, 0x63, 0x6f, 0x64, 0x65, 0x00, 0x00, 0xfe, 0xfc, 0x87, 0x7f}},
        {2, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7f, 0xb8, 0x63, 0x61, 0x72, 0x74, 0x65, 0x00}},
        {3, {0x4c, 0xe4, 0xc7, 0x30, 0x30, 0xe7, 0xbf, 0x8e, 0x78, 0x8b, 0x03, 0x36, 0x1c, 0xfc, 0xb1, 0x95}},
        {3, {0x0c, 0x00, 0x0f, 0x00, 0x07, 0xb8, 0x87, 0xb8, 0xe3, 0x33, 0xe0, 0x27, 0xec, 0x07, 0xcf, 0x07}},
        {9, {0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 0x30, 0x38, 0x50, 0x72, 0x65, 0x68, 0x69, 0x73, 0x74, 0x6f}},
        {17, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7f, 0xb8, 0x62, 0x6f, 0x75, 0x6c, 0x61, 0x00, 0x00, 0xfe}},
        {4, {0x07, 0xcc, 0x1f, 0xef, 0xff, 0x7f, 0x30, 0x38, 0x47, 0x6c, 0x61, 0x63, 0x65, 0x20, 0x26, 0x20}},
    };
    for (const T& c : cases) {
        Pair p(a);
        Game g{p};
        g.init_devices();
        p.cmd(CommandKind::SongBegin, c.slot);
        p.cmd(CommandKind::SongEnd, c.slot, c.t);
        p.cmd(CommandKind::OutputStart, 0);
        p.cmd(CommandKind::OutputReady, 1);
        for (int i = 0; i < 3000; ++i) p.block();
    }
    // a device tail override
    Pair p(a);
    Tail dt{};
    dt.fill(0x11);
    p.cmd(CommandKind::DeviceInit, 1, dt);
    std::printf("explicit tails: byte-equal\n");
}

// Two engines are independent objects (no global state), driven interleaved.
void test_two_engines(const Assets& a) {
    Pair p1(a), p2(a);
    Game g1{p1}, g2{p2};
    g1.init_devices();
    g2.init_devices();
    g1.activate(1);
    g2.activate(9);
    for (int i = 0; i < 2500; ++i) {
        if (i % 50 == 0) g1.sfx(static_cast<unsigned>(i / 50) % 11);
        if (i % 70 == 0) g2.sfx(static_cast<unsigned>(i / 70) % 11);
        p1.block();
        p2.block();
    }
    std::printf("two engines interleaved: byte-equal\n");
}

// What the optional decoder-window input changes: both engines run two order loops of every
// song; reports the slots whose output differs without it. Informational (the engine with the
// input is the one proven equal above).
void report_packed_sensitivity(const Assets& a) {
    std::string diff;
    for (unsigned slot : kSlots) {
        Engine with(a.view(true)), without(a.view(false));
        for (Engine* e : {&with, &without}) {
            e->apply(Command::device_init(true));
            e->apply(Command::song_begin(static_cast<u16>(slot)));
            e->apply(Command::song_end(static_cast<u16>(slot)));
            e->apply(Command::output_ready(true));
            e->apply(Command::output_start());
        }
        auto order = [](const Engine& e) {
            const auto d = e.debug_view().data;
            return static_cast<u16>(d[0x0B86] | d[0x0B87] << 8);
        };
        bool differs = false;
        unsigned loops = 0;
        u16 prev = 0;
        for (int i = 0; i < 120000 && loops < 2 && !differs; ++i) {
            differs = with.mix_block() != without.mix_block();
            if (order(with) < prev) ++loops;
            prev = order(with);
        }
        if (differs) { diff += ' '; diff += std::to_string(slot); }
    }
    std::printf("songs whose first two order loops depend on the packed decoder window:%s\n", diff.empty() ? " none" : diff.c_str());
}

// Does the stale loader padding reach the PCM? Two order loops of every song with the reference
// tail against a tail that differs in its first four bytes (the bytes the reference's history
// changes) and against a tail that differs in all sixteen. Informational.
void report_tail_sensitivity(const Assets& a) {
    for (int variant = 0; variant < 2; ++variant) {
        std::string diff;
        for (unsigned slot : kSlots) {
            Engine base(a.view()), alt(a.view());
            Tail t{};
            std::memcpy(t.data(), ac_ref_song_tail[slot], 16);
            for (std::size_t i = 0; i < (variant == 0 ? 4u : 16u); ++i) t[i] = static_cast<u8>(0x3f ^ t[i] ^ (i * 37));
            for (Engine* e : {&base, &alt}) {
                e->apply(Command::device_init(true));
                e->apply(Command::song_begin(static_cast<u16>(slot)));
                Command c = Command::song_end(static_cast<u16>(slot));
                if (e == &alt) c.tail = t;
                e->apply(c);
                e->apply(Command::output_ready(true));
                e->apply(Command::output_start());
            }
            auto order = [](const Engine& e) {
                const auto d = e.debug_view().data;
                return static_cast<u16>(d[0x0B86] | d[0x0B87] << 8);
            };
            bool differs = false;
            unsigned loops = 0;
            u16 prev = 0;
            for (int i = 0; i < 120000 && loops < 2 && !differs; ++i) {
                differs = base.mix_block() != alt.mix_block();
                if (order(base) < prev) ++loops;
                prev = order(base);
            }
            if (differs) { diff += ' '; diff += std::to_string(slot); }
        }
        std::printf("songs whose PCM depends on %s of the module tail:%s\n", variant == 0 ? "the first 4 bytes" : "all 16 bytes", diff.empty() ? " none" : diff.c_str());
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: audio_parity <game data dir>\n"); return 2; }
    g_dir = argv[1];
    try {
        CHECK(kAudioBlock.to_ns() == static_cast<std::int64_t>(kBlockNs), "block period");
        u8 irq[32], chars[192];
        std::memcpy(irq, ac_ref_irq_table, 32);
        std::memcpy(chars, ac_ref_char_table, 192);
        ref_init_image(irq, chars);
        const Assets a = load_assets();
        std::uint64_t total = 0;
        for (unsigned slot : kSlots) test_song(a, slot, total);
        test_slash_b(a, total);
        test_gating(a);
        test_tail_override(a);
        test_two_engines(a);
        report_packed_sensitivity(a);
        report_tail_sensitivity(a);
        std::printf("audio_parity: %llu PCM blocks in the song and /B runs; byte-equal\n", (unsigned long long)total);
    } catch (const Abort&) {
        std::printf("audio_parity: FAILED\n");
        return 1;
    }
    return g_failures ? 1 : 0;
}
