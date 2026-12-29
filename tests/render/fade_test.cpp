// Smooth palette fades (PresenterSettings::smooth_fades) on scenes published by a real Game.
//
// Each scenario drives the Game through a sequence that changes the palette (start-up, the menu
// and its screens, a level, in-game fades, the exit tally, the world map, game over, the ending,
// the CASTLE picture, fades disabled by the original's option, the late-year screens, the intro
// picture), pushes every publication into presenters and samples them at sub-step times on a
// 1 ms grid plus at the exact step instants. A model that sees the same publications (distinct
// pictures, as the presenter keeps them) says what every sample must show:
//
//   - the picture of the record on screen at the presentation time (now - kPresentationDelay),
//     its colours mapped through the palette; when the NEXT record's palette continues a fade
//     (Scene::palette_change == Fade), differs, and both pictures show video, every entry is
//     blended at the fraction of the logical interval between the two records, rounded once;
//   - properties read from the presenter's output pixels, not from the model: every changing
//     entry lies between its two endpoints and moves monotonically with time; an entry that does
//     not change is constant; at a step instant the picture equals the faithful one; a cut
//     (palette change not marked as a fade) is held until the next record's own instant;
//   - a fade step is never a jump (no channel moves by more than 4 DAC units between two
//     publications of one fade);
//   - two presenters sampled at different rates agree where both are sampled;
//   - smooth_fades off: the palette is the stepped one (the faithful picture of the record on
//     screen), also with smooth_transitions on (front-end palette fades are not a transition);
//   - interpolation + smooth_transitions + smooth_fades together: where nothing fades the picture
//     equals the same presenter without smooth_fades, and where a fade is active each pixel is
//     the blend of the stepped pixel's entries.
//
// The retrace-paced fades (PRESENT, MENU, CASTLE, the exit fades) carry a look-ahead
// (Scene::palette_ahead). It is validated against the records published afterwards (every
// entry's colour at each retrace up to its next change), and the pictures it governs are checked
// per entry from the output pixels: between the colours of its last and its next change, monotone,
// exact at its own instants, no staircase (no jump above what a linear pass allows for the time
// between two samples), entries that do not change again constant, the last step instant exact.
//
// Usage: pre2-fade-test [game-data-folder] [scenario...]   (default folder: $PRE2_GAME_DATA)
// PRE2_FADE_DEBUG_ENTRY=<n> prints the history of palette entry n with its look-ahead.
// Environment: PRE2_FADE_INVENTORY=1 prints the palette-changing sequences each scenario
// published; PRE2_FADE_PNG=<folder> writes mid-fade pictures there (one per 12 fade steps).
// Exit 0 = pass, 1 = failure, 2 = no data.
#include <algorithm>
#include <definitive/tiles.hpp>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/keys.hpp"
#include "core/logical_time.hpp"
#include "game/state.hpp"
#include "render/faithful.hpp"
#include "render/presenter.hpp"
#include "render/scene_compare.hpp"
#include "runtime/game.hpp"

namespace {

using namespace pre2;

int failures = 0;
std::string current_scenario;
void fail(const std::string& what, LogicalTime t) {
    if (++failures <= 40) std::printf("FAIL [%s] %s at t=%.4f s\n", current_scenario.c_str(), what.c_str(), t.seconds());
}

LogicalTime ms(std::int64_t v) { return LogicalDuration::from_ns(v * 1'000'000LL); }
std::int64_t ns_of(LogicalDuration d) { return d.to_ns(); }

// ---- PNG (stored deflate) -------------------------------------------------------------------------

u32 crc32(const u8* p, std::size_t n, u32 c = 0) {
    c = ~c;
    for (std::size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}
void put32(std::vector<u8>& v, u32 x) {
    for (int s = 24; s >= 0; s -= 8) v.push_back(static_cast<u8>(x >> s));
}
void chunk(std::vector<u8>& out, const char* type, const std::vector<u8>& data) {
    put32(out, static_cast<u32>(data.size()));
    std::vector<u8> body(type, type + 4);
    body.insert(body.end(), data.begin(), data.end());
    out.insert(out.end(), body.begin(), body.end());
    put32(out, crc32(body.data(), body.size()));
}
bool write_png(const std::string& path, int w, int h, const std::vector<u32>& xrgb) {
    std::vector<u8> raw;
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        for (int x = 0; x < w; ++x) {
            const u32 c = xrgb[static_cast<std::size_t>(y * w + x)];
            raw.push_back(static_cast<u8>(c >> 16));
            raw.push_back(static_cast<u8>(c >> 8));
            raw.push_back(static_cast<u8>(c));
        }
    }
    std::vector<u8> z = {0x78, 0x01};
    for (std::size_t at = 0; at < raw.size();) {
        const std::size_t n = raw.size() - at < 65535 ? raw.size() - at : 65535;
        z.push_back(at + n == raw.size() ? 1 : 0);
        z.push_back(static_cast<u8>(n));
        z.push_back(static_cast<u8>(n >> 8));
        z.push_back(static_cast<u8>(~n));
        z.push_back(static_cast<u8>(~n >> 8));
        z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(at), raw.begin() + static_cast<std::ptrdiff_t>(at + n));
        at += n;
    }
    u32 a = 1, b = 0;
    for (u8 v : raw) {
        a = (a + v) % 65521;
        b = (b + a) % 65521;
    }
    put32(z, (b << 16) | a);
    std::vector<u8> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<u8> ihdr;
    put32(ihdr, static_cast<u32>(w));
    put32(ihdr, static_cast<u32>(h));
    ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});
    chunk(png, "IHDR", ihdr);
    chunk(png, "IDAT", z);
    chunk(png, "IEND", {});
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
    return std::fclose(f) == 0 && ok;
}

// ---- the model ------------------------------------------------------------------------------------

struct Rec {
    LogicalTime at;
    Scene scene;
    std::unique_ptr<render::IndexedFrame> frame;   // the faithful picture, rendered on demand
};

struct Located {
    const Rec* a = nullptr;      // the record on screen at the presentation time
    const Rec* b = nullptr;      // the next record, if published
    bool fade = false;           // a pair blend (no look-ahead on a)
    double u = 0;                // position in [a.at, b.at)
    bool ramp = false;           // a carries a look-ahead: every entry on its own ramp
    std::size_t ai = 0;          // index of a in the model's history
    LogicalTime t{};             // the presentation time
};

// One entry's ramp: from the instant of its last change to the instant of its next one.
struct RampInfo {
    bool active = false;
    LogicalTime from{}, to{};
    assets::Rgb6 c0{}, c1{};
};

u32 colour(const assets::Rgb6& c) {
    return 0xFF000000u | static_cast<u32>(render::expand6(c.r)) << 16 | static_cast<u32>(render::expand6(c.g)) << 8 | render::expand6(c.b);
}
u32 channel(double ea, double eb, double u) { return static_cast<u32>(std::floor(ea + (eb - ea) * u + 0.5)); }
u32 blend(const assets::Rgb6& a, const assets::Rgb6& b, double u) {
    return 0xFF000000u | channel(render::expand6(a.r), render::expand6(b.r), u) << 16 | channel(render::expand6(a.g), render::expand6(b.g), u) << 8 |
           channel(render::expand6(a.b), render::expand6(b.b), u);
}

struct Stats {
    long records = 0, fade_pairs = 0, cut_changes = 0, samples = 0, fade_samples = 0, cut_samples = 0, exact = 0, off_samples = 0, combo_samples = 0,
         pair_compare = 0, long_pairs = 0, fade_outside_morph = 0, ramp_samples = 0, ramp_entry_samples = 0, ramp_moving = 0, ramp_exact = 0, ahead_records = 0,
         ahead_entries = 0, ahead_skipped = 0, ahead_wrong = 0;
    int max_staircase = 0;     // the largest channel jump seen between two samples of one ramp, in 1/1000 of what a linear pass allows
    int longest_fade_run = 0;
};

class Model {
public:
    explicit Model(const render::PresenterAssets& pa) : pa_(pa) {}

    // Returns the new record, or null when the publication repeats the newest picture.
    const Rec* push(const ScenePublication& p) {
        if (!recs_.empty() && render::same_picture(recs_.back()->scene, p.scene)) {
            const PaletteChange keep = recs_.back()->scene.palette_change;
            recs_.back()->scene = p.scene;
            recs_.back()->scene.palette_change = keep;
            return nullptr;
        }
        auto r = std::make_unique<Rec>();
        r->at = p.at;
        r->scene = p.scene;
        recs_.push_back(std::move(r));
        if (recs_.size() > 48) recs_.pop_front();
        return recs_.back().get();
    }
    const Rec* previous_of(const Rec* r) const {
        for (std::size_t i = 1; i < recs_.size(); ++i)
            if (recs_[i].get() == r) return recs_[i - 1].get();
        return nullptr;
    }

    const render::IndexedFrame& faithful(const Rec& r) {
        Rec& m = const_cast<Rec&>(r);
        if (!m.frame) {
            m.frame = std::make_unique<render::IndexedFrame>();
            render::RenderAssets ra;
            ra.game = pa_.game;
            ra.sprites = pa_.sprites;
            ra.level = r.scene.level < pa_.levels.size() ? &pa_.levels[r.scene.level] : nullptr;
            render::render_faithful(r.scene, ra, *m.frame);
        }
        return *m.frame;
    }

    // Where `now` falls, with the presentation delay applied.
    Located locate(LogicalTime now, bool delayed) const {
        Located l;
        if (recs_.empty()) return l;
        LogicalTime t = now;
        if (delayed) t = now < render::kPresentationDelay ? LogicalTime{} : now - render::kPresentationDelay;
        if (t < recs_.front()->at) t = recs_.front()->at;
        std::size_t at = 0;
        while (at + 1 < recs_.size() && recs_[at + 1]->at <= t) ++at;
        l.a = recs_[at].get();
        l.ai = at;
        l.t = t;
        if (at + 1 < recs_.size() && recs_[at + 1]->at <= now) l.b = recs_[at + 1].get();
        l.ramp = l.b && l.a->scene.palette_ahead;
        if (!l.ramp && l.b && l.b->scene.palette_change == PaletteChange::Fade && l.a->scene.kind == l.b->scene.kind &&
            l.a->scene.level_epoch == l.b->scene.level_epoch && !l.a->scene.blank && !l.b->scene.blank && l.a->scene.palette != l.b->scene.palette &&
            l.b->at > l.a->at && t > l.a->at) {
            // The blend is complete at b and lasts at most one presentation delay (the
            // destination of a longer interval is only known that long before its instant).
            const LogicalTime start = l.b->at - l.a->at > render::kPresentationDelay ? l.b->at - render::kPresentationDelay : l.a->at;
            l.fade = t > start;
            l.u = l.fade ? (t - start).seconds() / (l.b->at - start).seconds() : 0;
        }
        return l;
    }

    // The ramp of entry e at the located picture, from the history (the same rules as the
    // presenter, written out again): it starts at the last change of the entry within the run of
    // records that carry a look-ahead and continue each other, and ends at the time the
    // look-ahead gives for its next change.
    RampInfo ramp_of(const Located& l, std::size_t e) const {
        RampInfo ri;
        const PaletteAhead& ah = *l.a->scene.palette_ahead;
        if (ah.retraces[e] == 0) return ri;
        std::size_t k = l.ai;
        while (k > 0) {
            const Scene& before = recs_[k - 1]->scene;
            if (!before.palette_ahead || before.palette_ahead->retraces[e] == 0 || !(before.palette[e] == l.a->scene.palette[e]) || !continues(before, recs_[k]->scene)) break;
            --k;
        }
        ri.from = recs_[k]->at;
        ri.to = ah.first_at;
        for (unsigned n = 1; n < ah.retraces[e]; ++n) ri.to = ri.to + kRetrace;
        ri.c0 = l.a->scene.palette[e];
        ri.c1 = ah.next[e];
        ri.active = ri.to > ri.from;
        return ri;
    }
    static bool continues(const Scene& a, const Scene& b) {
        return a.kind == b.kind && a.level_epoch == b.level_epoch && !a.blank && !b.blank && (a.palette == b.palette || b.palette_change == PaletteChange::Fade);
    }
    double ramp_fraction(const Located& l, const RampInfo& ri) const {
        if (l.t <= ri.from) return 0;
        if (l.t >= ri.to) return 1;
        return (l.t - ri.from).seconds() / (ri.to - ri.from).seconds();
    }

    // The picture the model says is shown: the faithful picture of `a`, coloured through the
    // palette (blended when fading).
    void expected(const Located& l, bool fades_on, std::vector<u32>& px, int& w, int& h) {
        const render::IndexedFrame& f = faithful(*l.a);
        w = f.width;
        h = f.height;
        std::array<u32, 256> lut{};
        for (std::size_t i = 0; i < 256; ++i)
            lut[i] = l.a->scene.blank ? 0xFF000000u : (fades_on && l.fade ? blend(l.a->scene.palette[i], l.b->scene.palette[i], l.u) : colour(l.a->scene.palette[i]));
        if (fades_on && l.ramp && !l.a->scene.blank) {
            for (std::size_t i = 0; i < 256; ++i) {
                const RampInfo ri = ramp_of(l, i);
                if (ri.active) lut[i] = blend(ri.c0, ri.c1, ramp_fraction(l, ri));
            }
        }
        px.resize(f.pixels.size());
        for (std::size_t i = 0; i < px.size(); ++i) px[i] = lut[f.pixels[i]];
    }

private:
    render::PresenterAssets pa_;
    std::deque<std::unique_ptr<Rec>> recs_;
};

// ---- scripted input ---------------------------------------------------------------------------------

struct Keys {
    Game* game = nullptr;
    std::multimap<LogicalTime, Key> releases;
    void tap(Key k, int retraces = 4) {
        game->key_event(k, true);
        releases.emplace(game->now() + LogicalDuration::from_ns(retraces * 14'271'000LL), k);
    }
    void hold(Key k) { game->key_event(k, true); }
    void release(Key k) { game->key_event(k, false); }
};

using Policy = std::function<void(Game&, LogicalTime, Keys&)>;

struct Scenario {
    const char* name;
    std::optional<Game::DirectStart> start;
    GameConfig config;
    LogicalTime length;
    Policy policy;
    bool combo = false;          // also run the interpolation + transitions + fades presenters
    bool no_fades_expected = false;
    long min_fade_pairs = 0;
    long min_cuts = 0;
    const char* note = "";
};

// ---- the run ------------------------------------------------------------------------------------------

struct Track {
    const Rec* a = nullptr;
    double last_u = -1;
    std::map<int, std::array<int, 3>> last;    // per tracked index: channel values at last_u
};

// What the previous sample of an entry on a ramp showed.
struct RampTrack {
    LogicalTime t{}, from{}, to{};
    std::array<int, 3> v{}, ea{}, eb{};
};

// A record as it was published, for checking the look-aheads against what came after.
struct Hist {
    LogicalTime at;
    std::array<assets::Rgb6, 256> palette;
    std::shared_ptr<const PaletteAhead> ahead;
    PaletteChange change;
    SceneKind kind;
    u32 epoch;
    bool blank;
};

struct Run {
    const assets::AssetStore& store;
    const render::PresenterAssets& pa;
    Stats st;
};

bool inventory() { return std::getenv("PRE2_FADE_INVENTORY") != nullptr; }
const char* png_dir() { return std::getenv("PRE2_FADE_PNG"); }

std::string describe(const Scene& s) {
    char b[96];
    if (s.kind == SceneKind::Gameplay) std::snprintf(b, sizeof b, "gameplay level %u%s", s.level, s.game.world_valid() ? "" : " (cleared image)");
    else if (s.kind == SceneKind::Screen) std::snprintf(b, sizeof b, "screen kind %d picture %d", static_cast<int>(s.screen.kind), static_cast<int>(s.screen.picture));
    else std::snprintf(b, sizeof b, "none");
    return b;
}

struct InvRun {
    bool active = false;
    LogicalTime start{};
    int steps = 0;
    double min_ms = 1e9, max_ms = 0;
    int lo = 256, hi = -1, max_delta = 0;
    std::string what;
    LogicalTime last_at{};
    int dir = 0;   // the sign of the last change of the sum of all channels
};

// The look-aheads against what actually happened: at every retrace after a record, up to the one
// of an entry's next change, the entry's colour in the records published by then is what the
// look-ahead said (unchanged before, the predicted colour at its instant); an entry marked as not
// changing again is the same in the next record. Checked while the pictures keep
// continuing each other (a cut or a gate ends the check for that record).
bool continuing(const Hist& a, const Hist& b) {
    return a.kind == b.kind && a.epoch == b.epoch && !a.blank && !b.blank && (a.palette == b.palette || b.change == PaletteChange::Fade);
}

void validate_ahead(const std::vector<Hist>& h, Stats& st) {
    for (std::size_t i = 0; i < h.size(); ++i) {
        if (!h[i].ahead) continue;
        ++st.ahead_records;
        const PaletteAhead& a = *h[i].ahead;
        for (std::size_t e = 0; e < 256; ++e) {
            if (a.retraces[e] == 0) {
                // No further change: the next record keeps the colour.
                for (std::size_t k = i + 1; k < h.size() && k == i + 1 && continuing(h[k - 1], h[k]); ++k) {
                    ++st.ahead_entries;
                    if (!(h[k].palette[e] == h[i].palette[e])) {
                        ++st.ahead_wrong;
                        if (st.ahead_wrong <= 12) std::printf("  WRONG0 record %.5f entry %zu: %d,%d,%d -> record %.5f %d,%d,%d\n", h[i].at.seconds(), e, h[i].palette[e].r, h[i].palette[e].g, h[i].palette[e].b, h[k].at.seconds(), h[k].palette[e].r, h[k].palette[e].g, h[k].palette[e].b);
                        fail("a look-ahead said entry " + std::to_string(e) + " does not change again, yet it did", h[k].at);
                        break;
                    }
                }
                continue;
            }
            LogicalTime when = a.first_at;
            std::size_t k = i;
            for (unsigned n = 1; n <= a.retraces[e]; ++n) {
                bool broken = false;
                while (k + 1 < h.size() && h[k + 1].at <= when) {
                    if (!continuing(h[k], h[k + 1])) {
                        broken = true;
                        break;
                    }
                    ++k;
                }
                if (broken) {
                    ++st.ahead_skipped;
                    break;
                }
                ++st.ahead_entries;
                const assets::Rgb6& want = n < a.retraces[e] ? h[i].palette[e] : a.next[e];
                if (!(h[k].palette[e] == want)) {
                    ++st.ahead_wrong;
                    if (st.ahead_wrong <= 12) std::printf("  WRONGN record %.5f entry %zu n=%u/%u: got %d,%d,%d want %d,%d,%d first_at %.5f\n", h[i].at.seconds(), e, n, a.retraces[e], h[k].palette[e].r, h[k].palette[e].g, h[k].palette[e].b, want.r, want.g, want.b, a.first_at.seconds());
                    fail("a look-ahead mispredicted entry " + std::to_string(e) + " at retrace " + std::to_string(n) + " of " + std::to_string(a.retraces[e]), when);
                    break;
                }
                when = when + kRetrace;
            }
        }
    }
}

void run_scenario(const Scenario& sc, Run& r) {
    current_scenario = sc.name;
    Game::Options options;
    options.direct_start = sc.start;
    options.collect_scenes = true;
    Game game(r.store, sc.config, options);
    Keys keys;
    keys.game = &game;

    Model model(r.pa);
    render::Presenter A(r.pa), B(r.pa), F(r.pa), C(r.pa), D(r.pa);
    render::PresenterSettings fades;
    fades.smooth_fades = true;
    render::PresenterSettings fades_original = fades;
    const bool check_hd_palette = std::string_view(sc.name) == "level_fades";
    if (check_hd_palette) fades.tile_levels = 1u;
    def::TileArt hd_tiles;
    if (check_hd_palette) {
        const auto& graphics = r.pa.levels[0].tiles.graphic;
        std::vector<std::uint8_t> sheet(512 * 512);
        for (int y = 0; y < 512; ++y)
            for (int x = 0; x < 512; ++x)
                sheet[static_cast<std::size_t>(y * 512 + x)] =
                    graphics[static_cast<std::size_t>(y / 32 * 16 + x / 32)].pixels[static_cast<std::size_t>(y / 2 % 16 * 16 + x / 2 % 16)];
        if (!hd_tiles.load_indexed({16, 16, 16}, 4, 512, 512, std::move(sheet), 16))
            throw std::runtime_error("could not load synthetic level-zero indexed art");
    }
    render::PresenterSettings transitions_only;
    transitions_only.smooth_transitions = true;
    render::PresenterSettings combo_on;
    combo_on.interpolation = true;
    combo_on.smooth_transitions = true;
    combo_on.smooth_fades = true;
    render::PresenterSettings combo_off = combo_on;
    combo_off.smooth_fades = false;

    render::RgbFrame outA, outB, outF, outC, outD;
    std::vector<u32> exp, hd_pixels;
    std::optional<std::array<assets::Rgb6, 256>> first_level_palette;
    bool saw_level_palette_change = false;
    int hd_palette_samples = 0;
    std::optional<std::array<u32, 16>> last_hd_palette;
    int ew = 0, eh = 0;
    Track track;
    std::map<int, RampTrack> ramp_track;
    std::vector<Hist> hist;
    std::set<LogicalTime> extra_times;   // exact step instants and quarter points to land on
    InvRun inv;
    long png_count = 0, fade_pair_index = 0, ramp_png_index = 0;
    int run_len = 0;
    const char* dir = png_dir();

    const auto finish_run = [&]() {
        if (!inv.active) return;
        r.st.longest_fade_run = std::max(r.st.longest_fade_run, inv.steps);
        if (inventory())
            std::printf("  fade%s %-34s from %8.3f s: %4d steps, step period %.2f..%.2f ms, entries %d..%d, largest channel step %d\n", inv.dir > 0 ? " in " : " out", inv.what.c_str(),
                        inv.start.seconds(), inv.steps, inv.min_ms, inv.max_ms, inv.lo, inv.hi, inv.max_delta);
        inv = InvRun{};
    };

    const auto on_record = [&](const Rec& rec) {
        ++r.st.records;
        if (const char* dbg = std::getenv("PRE2_FADE_DEBUG_ENTRY")) {
            const std::size_t e = static_cast<std::size_t>(std::atoi(dbg));
            const assets::Rgb6& c = rec.scene.palette[e];
            const PaletteAhead* ah = rec.scene.palette_ahead.get();
            std::printf("  DBG %.5f entry %zu = %d,%d,%d  ahead n=%d next=%d,%d,%d first_at=%.5f\n", rec.at.seconds(), e, c.r, c.g, c.b, ah ? ah->retraces[e] : -1,
                        ah ? ah->next[e].r : 0, ah ? ah->next[e].g : 0, ah ? ah->next[e].b : 0, ah ? ah->first_at.seconds() : 0.0);
        }
        hist.push_back(Hist{rec.at, rec.scene.palette, rec.scene.palette_ahead, rec.scene.palette_change, rec.scene.kind, rec.scene.level_epoch, rec.scene.blank});
        extra_times.insert(rec.at + render::kPresentationDelay);
        const Rec* prev = model.previous_of(&rec);
        if (!prev || prev->scene.palette == rec.scene.palette) return;
        // The palette changed with this record.
        int lo = 256, hi = -1, delta = 0, changed = 0, direction = 0;
        for (int i = 0; i < 256; ++i) {
            const assets::Rgb6& x = prev->scene.palette[static_cast<std::size_t>(i)];
            const assets::Rgb6& y = rec.scene.palette[static_cast<std::size_t>(i)];
            if (x.r == y.r && x.g == y.g && x.b == y.b) continue;
            ++changed;
            direction += (y.r + y.g + y.b) - (x.r + x.g + x.b);
            lo = std::min(lo, i);
            hi = std::max(hi, i);
            delta = std::max({delta, std::abs(x.r - y.r), std::abs(x.g - y.g), std::abs(x.b - y.b)});
        }
        const bool fade = rec.scene.palette_change == PaletteChange::Fade;
        if (!fade) {
            finish_run();
            ++r.st.cut_changes;
            if (inventory())
                std::printf("  cut    %-34s at   %8.3f s: %d entries (%d..%d), largest channel jump %d%s\n", describe(rec.scene).c_str(), rec.at.seconds(), changed, lo, hi,
                            delta, rec.scene.blank ? ", video off" : "");
            return;
        }
        ++r.st.fade_pairs;
        if (!(rec.scene.kind == SceneKind::Screen && rec.scene.screen.picture == ScreenPicture::Present)) ++r.st.fade_outside_morph;
        if (delta > 4 && inventory()) {
            for (int i = 0; i < 256; ++i) {
                const assets::Rgb6& x = prev->scene.palette[static_cast<std::size_t>(i)];
                const assets::Rgb6& y = rec.scene.palette[static_cast<std::size_t>(i)];
                if (std::abs(x.r - y.r) > 4 || std::abs(x.g - y.g) > 4 || std::abs(x.b - y.b) > 4)
                    std::printf("    entry %d: %d,%d,%d -> %d,%d,%d (prev record at %.4f)\n", i, x.r, x.g, x.b, y.r, y.g, y.b, prev->at.seconds());
            }
        }
        if (delta > 4) fail("a fade step moves a channel by more than 4 DAC units (" + std::to_string(delta) + ")", rec.at);
        const double period = (rec.at - prev->at).seconds() * 1000.0;
        if (period > render::kPresentationDelay.seconds() * 1000.0 + 1e-6) ++r.st.long_pairs;
        const std::string what = describe(rec.scene);
        if (inv.active && (inv.dir * direction < 0 || inv.what != what || (prev->at - inv.last_at).seconds() > 0.2)) finish_run();
        if (!inv.active) {
            inv.active = true;
            inv.start = prev->at;
            inv.what = what;
        }
        if (direction != 0) inv.dir = direction;
        ++inv.steps;
        inv.last_at = rec.at;
        inv.min_ms = std::min(inv.min_ms, period);
        inv.max_ms = std::max(inv.max_ms, period);
        inv.lo = std::min(inv.lo, lo);
        inv.hi = std::max(inv.hi, hi);
        inv.max_delta = std::max(inv.max_delta, delta);
        // Sample the middle of the pair as well as the exact instants.
        const std::int64_t len = ns_of(rec.at - prev->at);
        for (int q : {250, 500, 750}) extra_times.insert(prev->at + render::kPresentationDelay + LogicalDuration::from_ns(len * q / 1000));
        (void)run_len;
    };

    // The check of one sample of presenter A (smooth_fades only).
    const auto check_fades = [&](LogicalTime now) {
        const Located l = model.locate(now, true);
        if (!l.a) return;
        ++r.st.samples;
        model.expected(l, true, exp, ew, eh);
        if (outA.width != ew || outA.height != eh || outA.xrgb != exp) {
            std::size_t bad = 0;
            while (bad < exp.size() && bad < outA.xrgb.size() && outA.xrgb[bad] == exp[bad]) ++bad;
            std::string more;
            if (bad < exp.size() && bad < outA.xrgb.size()) {
                const render::IndexedFrame& ff = model.faithful(*l.a);
                const std::size_t e = bad < ff.pixels.size() ? ff.pixels[bad] : 0;
                char b[200];
                std::snprintf(b, sizeof b, " entry %zu: presenter %06X, model %06X, ramp=%d", e, outA.xrgb[bad] & 0xFFFFFFu, exp[bad] & 0xFFFFFFu, l.ramp ? 1 : 0);
                more = b;
                if (l.ramp) {
                    const RampInfo ri = model.ramp_of(l, e);
                    std::snprintf(b, sizeof b, " active=%d from=%.5f to=%.5f t=%.5f a.at=%.5f", ri.active ? 1 : 0, ri.from.seconds(), ri.to.seconds(), l.t.seconds(), l.a->at.seconds());
                    more += b;
                }
            }
            fail("smooth_fades picture differs from the model (first differing pixel " + std::to_string(bad) + ", u=" + std::to_string(l.u) + ")" + more, now);
            return;
        }
        const bool changing = l.b && l.a->scene.palette != l.b->scene.palette;
        if (l.fade) {
            ++r.st.fade_samples;
            // Properties from the output pixels: one pixel per palette index present.
            const render::IndexedFrame& f = model.faithful(*l.a);
            if (track.a != l.a) {
                track = Track{};
                track.a = l.a;
            }
            std::array<int, 256> pos;
            pos.fill(-1);
            for (std::size_t i = 0; i < f.pixels.size(); ++i)
                if (pos[f.pixels[i]] < 0) pos[f.pixels[i]] = static_cast<int>(i);
            for (int i = 0; i < 256; ++i) {
                if (pos[static_cast<std::size_t>(i)] < 0) continue;
                const u32 px = outA.xrgb[static_cast<std::size_t>(pos[static_cast<std::size_t>(i)])];
                const assets::Rgb6& pa_ = l.a->scene.palette[static_cast<std::size_t>(i)];
                const assets::Rgb6& pb_ = l.b->scene.palette[static_cast<std::size_t>(i)];
                const int ea[3] = {render::expand6(pa_.r), render::expand6(pa_.g), render::expand6(pa_.b)};
                const int eb[3] = {render::expand6(pb_.r), render::expand6(pb_.g), render::expand6(pb_.b)};
                const int v[3] = {static_cast<int>(px >> 16 & 255), static_cast<int>(px >> 8 & 255), static_cast<int>(px & 255)};
                for (int c = 0; c < 3; ++c) {
                    if (v[c] < std::min(ea[c], eb[c]) || v[c] > std::max(ea[c], eb[c])) fail("entry outside its endpoints", now);
                    if (ea[c] == eb[c] && v[c] != ea[c]) fail("an unchanged entry moved", now);
                }
                auto it = track.last.find(i);
                if (it != track.last.end() && l.u > track.last_u) {
                    for (int c = 0; c < 3; ++c)
                        if ((v[c] - it->second[static_cast<std::size_t>(c)]) * (eb[c] - ea[c]) < 0) fail("entry moved against its direction", now);
                }
                track.last[i] = {v[0], v[1], v[2]};
            }
            track.last_u = l.u;
            if (dir && ++fade_pair_index % 40 == 0 && std::fabs(l.u - 0.5) < 0.2) {
                char name[256];
                std::snprintf(name, sizeof name, "%s/%s_%03ld.png", dir, sc.name, png_count++);
                write_png(name, outA.width, outA.height, outA.xrgb);
            }
        } else if (l.ramp && !l.a->scene.blank) {
            ++r.st.ramp_samples;
            // Every entry of the picture, read from the output pixels: between the colour of its
            // last change and the colour of its next one, monotone, exact at its own instants, and
            // no staircase (a jump no larger than a linear pass over its whole length allows for
            // the time since the previous sample, plus one for the rounding).
            const render::IndexedFrame& f = model.faithful(*l.a);
            std::array<int, 256> pos;
            pos.fill(-1);
            for (std::size_t i = 0; i < f.pixels.size(); ++i)
                if (pos[f.pixels[i]] < 0) pos[f.pixels[i]] = static_cast<int>(i);
            for (int i = 0; i < 256; ++i) {
                if (pos[static_cast<std::size_t>(i)] < 0) continue;
                const u32 px = outA.xrgb[static_cast<std::size_t>(pos[static_cast<std::size_t>(i)])];
                const int v[3] = {static_cast<int>(px >> 16 & 255), static_cast<int>(px >> 8 & 255), static_cast<int>(px & 255)};
                const RampInfo ri = model.ramp_of(l, static_cast<std::size_t>(i));
                const assets::Rgb6& cur = l.a->scene.palette[static_cast<std::size_t>(i)];
                ++r.st.ramp_entry_samples;
                if (!ri.active) {
                    if (px != colour(cur)) fail("an entry that does not change again moved", now);
                    ramp_track.erase(i);
                    continue;
                }
                const int ea[3] = {render::expand6(ri.c0.r), render::expand6(ri.c0.g), render::expand6(ri.c0.b)};
                const int eb[3] = {render::expand6(ri.c1.r), render::expand6(ri.c1.g), render::expand6(ri.c1.b)};
                if (l.t <= ri.from && px != colour(ri.c0)) fail("a ramp does not start exactly at its last change", now);
                if (l.t >= ri.to && px != colour(ri.c1)) fail("a ramp does not end exactly at its next change", now);
                if (l.t > ri.from && l.t < ri.to) ++r.st.ramp_moving;
                for (int c = 0; c < 3; ++c)
                    if (v[c] < std::min(ea[c], eb[c]) || v[c] > std::max(ea[c], eb[c])) fail("a ramp leaves the colours of its two steps", now);
                auto it = ramp_track.find(i);
                const std::array<int, 3> ea3{ea[0], ea[1], ea[2]}, eb3{eb[0], eb[1], eb[2]};
                if (it != ramp_track.end() && it->second.from == ri.from && it->second.to == ri.to && it->second.ea == ea3 && it->second.eb == eb3 && l.t > it->second.t) {
                    const double span = (ri.to - ri.from).seconds();
                    const double dt = (l.t - it->second.t).seconds();
                    for (int c = 0; c < 3; ++c) {
                        const int dv = v[c] - it->second.v[static_cast<std::size_t>(c)];
                        if (dv * (eb[c] - ea[c]) < 0) fail("an entry moved against its direction along its ramp", now);
                        const double allowed = std::ceil(std::abs(eb[c] - ea[c]) * dt / span) + 1;
                        if (std::abs(dv) > allowed) fail("a staircase: an entry jumped by " + std::to_string(std::abs(dv)) + " where a linear ramp allows " + std::to_string(allowed), now);
                        if (std::abs(eb[c] - ea[c]) > 8) r.st.max_staircase = std::max(r.st.max_staircase, static_cast<int>(1000.0 * std::abs(dv) / std::max(1.0, allowed)));
                    }
                }
                ramp_track[i] = RampTrack{l.t, ri.from, ri.to, {v[0], v[1], v[2]}, ea3, eb3};
            }
            if (dir && ++ramp_png_index % 150 == 0) {
                char name[256];
                std::snprintf(name, sizeof name, "%s/%s_ramp_%03ld.png", dir, sc.name, png_count++);
                write_png(name, outA.width, outA.height, outA.xrgb);
            }
        } else if (changing) {
            ++r.st.cut_samples;   // a cut (or a gate): the stepped picture, already compared with the model
        }
        // At a step instant (u == 0) the picture is the faithful one.
        if (!l.fade && !l.ramp) {
            std::vector<u32> plain;
            int pw, ph;
            model.expected(l, false, plain, pw, ph);
            if (plain != exp) fail("a non-fading sample differs from the faithful picture", now);
        }
    };

    const auto check_exact = [&](LogicalTime now) {
        // The instant a record's own picture is due: it is the faithful one.
        const Located l = model.locate(now, true);
        if (!l.a || now < render::kPresentationDelay || (now - render::kPresentationDelay) != l.a->at) return;
        ++r.st.exact;
        std::vector<u32> plain;
        int pw, ph;
        model.expected(l, false, plain, pw, ph);
        if (!l.ramp) {
            if (outA.xrgb != plain) fail("at a step instant the picture is not the faithful one", now);
            return;
        }
        // A fade with a look-ahead: the entries that step here (their ramp starts at this instant)
        // and those that do not change again show their exact colour; the others are on their ramps.
        const render::IndexedFrame& f = model.faithful(*l.a);
        std::array<bool, 256> exact;
        for (std::size_t e = 0; e < 256; ++e) {
            const RampInfo ri = model.ramp_of(l, e);
            exact[e] = !ri.active || ri.from >= l.t;
            if (exact[e]) ++r.st.ramp_exact;
        }
        for (std::size_t i = 0; i < plain.size() && i < f.pixels.size(); ++i)
            if (exact[f.pixels[i]] && outA.xrgb[i] != plain[i]) {
                fail("at a step instant an entry that steps here is not exact", now);
                break;
            }
    };

    LogicalTime next_grid = ms(1);
    std::int64_t grid_index = 1;
    LogicalTime prev_render_a{}, prev_render_b{};
    (void)prev_render_a;
    (void)prev_render_b;
    std::vector<ScenePublication> pubs;

    while (game.now() < sc.length) {
        LogicalTime next = next_grid;
        if (!extra_times.empty() && *extra_times.begin() < next) next = *extra_times.begin();
        if (!keys.releases.empty() && keys.releases.begin()->first < next) next = keys.releases.begin()->first;
        if (next <= game.now()) {
            // A time already passed (a record arrived late): drop it.
            if (!extra_times.empty() && *extra_times.begin() <= game.now()) extra_times.erase(extra_times.begin());
            if (!keys.releases.empty() && keys.releases.begin()->first <= game.now()) {
                game.key_event(keys.releases.begin()->second, false);
                keys.releases.erase(keys.releases.begin());
            }
            if (next_grid <= game.now()) next_grid = ms(++grid_index);
            continue;
        }
        game.advance(next - game.now());
        game.take_audio();
        const LogicalTime now = game.now();
        if (check_hd_palette && game.scene().kind == SceneKind::Gameplay && game.scene().level == 0) {
            if (!first_level_palette) first_level_palette = game.scene().palette;
            else if (*first_level_palette != game.scene().palette) saw_level_palette_change = true;
        }
        for (ScenePublication& p : game.take_scenes()) {
            const Rec* rec = model.push(p);
            if (!rec && !hist.empty()) hist.back().ahead = p.scene.palette_ahead;
            for (render::Presenter* pr : {&A, &B, &F, &C, &D}) pr->push(p.scene, p.at);
            if (rec) on_record(*rec);
        }
        const bool on_grid = now == next_grid;
        const bool on_extra = !extra_times.empty() && *extra_times.begin() == now;
        if (on_extra) extra_times.erase(extra_times.begin());
        while (!keys.releases.empty() && keys.releases.begin()->first <= now) {
            game.key_event(keys.releases.begin()->second, false);
            keys.releases.erase(keys.releases.begin());
        }
        if (on_grid) next_grid = ms(++grid_index);

        // Presenter A every 4 ms and at the extra instants; B every 6 ms (compared where both are sampled).
        const std::int64_t gms = on_grid ? grid_index - 1 : -1;
        const bool a_now = on_extra || (on_grid && gms % 4 == 0);
        const bool b_now = on_grid && gms % 6 == 0;
        if (a_now) {
            A.render(now, fades, outA);
            if (check_hd_palette && saw_level_palette_change && A.layers().mapped_level == 0 &&
                hd_palette_samples < 4) {
                const auto& layers = A.layers();
                std::array<u32, 16> palette{};
                std::copy_n(layers.colours.begin(), palette.size(), palette.begin());
                const bool changed = last_hd_palette && *last_hd_palette != palette;
                last_hd_palette = palette;
                if (changed) {
                    hd_tiles.render<u32>(outA.width, outA.height, outA.xrgb,
                        [&](int x, int y) { return layers.addresses[static_cast<std::size_t>(y * outA.width + x)]; },
                        layers.colours, hd_pixels);
                    const int scale = hd_tiles.scale();
                    bool equal = outA.width == 320 && outA.height == 200 &&
                        hd_pixels.size() == static_cast<std::size_t>(outA.width * outA.height * scale * scale);
                    for (int y = 0; equal && y < outA.height; ++y) {
                        for (int x = 0; equal && x < outA.width; ++x) {
                            for (int dy = 0; equal && dy < scale; ++dy) {
                                for (int dx = 0; equal && dx < scale; ++dx) {
                                    if (hd_pixels[static_cast<std::size_t>((y * scale + dy) * outA.width * scale + x * scale + dx)] !=
                                        outA.xrgb[static_cast<std::size_t>(y * outA.width + x)])
                                        equal = false;
                                }
                            }
                        }
                    }
                    if (!equal) fail("HD indexed tiles do not follow the live fading palette", now);
                    ++hd_palette_samples;
                }
            }
            check_fades(now);
            check_exact(now);
        }
        if (b_now) {
            B.render(now, fades_original, outB);
            if (on_grid && gms % 12 == 0) {
                if (!a_now) A.render(now, fades, outA);
                ++r.st.pair_compare;
                if (outA.width != outB.width || outA.xrgb != outB.xrgb) fail("two sampling rates give different pictures", now);
            }
        }
        // Fades off: the stepped palette, with smooth_transitions on as well.
        if (on_grid && gms % 10 == 0) {
            F.render(now, transitions_only, outF);
            const Located l = model.locate(now, true);
            const TransitionKind tk = l.a ? l.a->scene.transition.kind : TransitionKind::None;
            if (l.a && (tk == TransitionKind::None || tk == TransitionKind::PaletteFade) && !(l.a->scene.kind == SceneKind::Screen && l.a->scene.screen.kind == ScreenKind::Ring)) {
                ++r.st.off_samples;
                model.expected(l, false, exp, ew, eh);
                if (outF.width != ew || outF.xrgb != exp) fail("smooth_fades off: not the stepped picture", now);
            }
        }
        // Everything on together: where nothing fades, equal to the presenter without fades; where
        // a fade is active, each pixel is the blend of the entries that give the stepped pixel.
        if (sc.combo && on_grid && gms % 6 == 1) {
            C.render(now, combo_on, outC);
            D.render(now, combo_off, outD);
            const Located l = model.locate(now, true);
            ++r.st.combo_samples;
            if (outC.width != outD.width || outC.height != outD.height) {
                fail("combined presenters differ in size", now);
            } else if (l.ramp) {
                for (std::size_t i = 0; i < outC.xrgb.size() && i < outD.xrgb.size(); ++i) {
                    if (outC.xrgb[i] == outD.xrgb[i]) continue;
                    bool ok = false;
                    for (std::size_t e = 0; e < 256 && !ok; ++e) {
                        const RampInfo ri = model.ramp_of(l, e);
                        ok = ri.active && colour(l.a->scene.palette[e]) == outD.xrgb[i] && blend(ri.c0, ri.c1, model.ramp_fraction(l, ri)) == outC.xrgb[i];
                    }
                    if (!ok) {
                        fail("combined: a pixel is not the ramp of its entry", now);
                        break;
                    }
                }
            } else if (!l.fade) {
                if (outC.xrgb != outD.xrgb) fail("combined: a non-fading sample differs from the presenter without fades", now);
            } else {
                for (std::size_t i = 0; i < outC.xrgb.size(); ++i) {
                    if (outC.xrgb[i] == outD.xrgb[i]) continue;
                    bool ok = false;
                    for (std::size_t e = 0; e < 16 && !ok; ++e)
                        ok = colour(l.a->scene.palette[e]) == outD.xrgb[i] && blend(l.a->scene.palette[e], l.b->scene.palette[e], l.u) == outC.xrgb[i];
                    if (!ok) {
                        fail("combined: a pixel is not a blend of its entry", now);
                        break;
                    }
                }
            }
        }
        if (on_grid) sc.policy(game, now, keys);
    }
    finish_run();
    validate_ahead(hist, r.st);
    if (check_hd_palette) {
        if (!saw_level_palette_change || hd_palette_samples < 3)
            fail("HD indexed palette coverage did not reach three samples during the level fade", game.now());
        else
            std::printf("  HD indexed palette: %d live fade samples match the original picture\n", hd_palette_samples);
    }
}

// ---- scenarios -------------------------------------------------------------------------------------------

// The menu picture, faded in (the first publication of the picture has a black palette).
bool menu_up(const Scene& s) {
    bool lit = false;
    for (std::size_t i = 0; i < 160; ++i) lit = lit || s.palette[i].r || s.palette[i].g || s.palette[i].b;
    return s.kind == SceneKind::Screen && s.screen.kind == ScreenKind::Picture && s.screen.picture == ScreenPicture::Menu &&
           s.transition.kind == TransitionKind::None && !s.blank && lit;
}
bool ring(const Scene& s, RingScreen which) { return s.kind == SceneKind::Screen && s.screen.kind == ScreenKind::Ring && s.screen.ring.screen == which; }

Policy nothing() { return [](Game&, LogicalTime, Keys&) {}; }

// A one-shot action at a logical time.
Policy at_times(std::vector<std::pair<std::int64_t, std::function<void(Game&, Keys&)>>> list) {
    auto state = std::make_shared<std::vector<std::pair<std::int64_t, std::function<void(Game&, Keys&)>>>>(std::move(list));
    return [state](Game& g, LogicalTime now, Keys& k) {
        for (auto it = state->begin(); it != state->end();) {
            if (now >= ms(it->first)) {
                it->second(g, k);
                it = state->erase(it);
            } else {
                ++it;
            }
        }
    };
}

// Menu: Space when the picture is up; the mode screen: Space after a second.
Policy menu_to_game() {
    struct S {
        bool menu = false;
        LogicalTime ring_seen{};
        bool ring_seen_set = false, ring_tapped = false;
    };
    auto s = std::make_shared<S>();
    return [s](Game& g, LogicalTime now, Keys& k) {
        const Scene& sc = g.scene();
        if (!s->menu && menu_up(sc) && now > ms(1000)) {
            s->menu = true;
            k.tap(Key::Space);
        }
        if (s->menu && ring(sc, RingScreen::ModeSelect)) {
            if (!s->ring_seen_set) {
                s->ring_seen_set = true;
                s->ring_seen = now;
            }
            if (!s->ring_tapped && now > s->ring_seen + ms(1200)) {
                s->ring_tapped = true;
                k.tap(Key::Space);
            }
        }
    };
}

Policy menu_to_code() {
    auto done = std::make_shared<bool>(false);
    return [done](Game& g, LogicalTime now, Keys& k) {
        if (!*done && menu_up(g.scene()) && now > ms(1000)) {
            *done = true;
            k.tap(Key::N2);
        }
    };
}

void poke_lights_off(Game& g) {
    PerLifeBlock& pl = g.debug_state().per_life;
    pl.lights.fading_in = false;
    pl.lights.fading_out = true;
    pl.lights.fade_step = 0;
    pl.lights.off = true;
}
void poke_lights_on(Game& g) {
    PerLifeBlock& pl = g.debug_state().per_life;
    pl.lights.fading_out = false;
    pl.lights.fading_in = true;
    pl.lights.fade_step = 0;
    pl.lights.off = false;
}

std::vector<Scenario> scenarios() {
    std::vector<Scenario> v;
    GameConfig plain;
    {
        Scenario s{"startup", std::nullopt, plain, ms(75'000), nothing()};
        s.note = "TITUS, PRESENT, the menu, the attract sequence (MENU2 picture, intro scene, demo)";
        s.min_fade_pairs = 100;
        v.push_back(s);
    }
    {
        Scenario s{"menu_mode_level", std::nullopt, plain, ms(60'000), menu_to_game()};
        s.note = "menu -> mode screen -> level 0 (exit fade, level start)";
        s.min_fade_pairs = 100;
        v.push_back(s);
    }
    {
        Scenario s{"menu_code", std::nullopt, plain, ms(30'000), menu_to_code()};
        s.note = "menu -> ENTER CODE screen";
        s.min_fade_pairs = 100;
        v.push_back(s);
    }
    {
        Scenario s{"level_fades", Game::DirectStart{0, false}, plain, ms(55'000),
                   at_times({{16000, [](Game& g, Keys&) { poke_lights_off(g); }},
                             {21000, [](Game& g, Keys&) { poke_lights_on(g); }},
                             {25000, [](Game& g, Keys&) { poke_lights_off(g); }},
                             {27000, [](Game& g, Keys&) { poke_lights_on(g); }}})};
        s.combo = true;
        s.note = "level 0: lights-off and lights-on fades during play (the trigger effect's state), the second pair interrupted";
        s.min_fade_pairs = 60;
        v.push_back(s);
    }
    {
        Scenario s{"level_exit", Game::DirectStart{0, false}, plain, ms(80'000),
                   at_times({{16000, [](Game& g, Keys&) { g.debug_state().per_life.outcome.level_end = LevelEnd::Exit; }}})};
        s.combo = true;
        s.note = "level 0 exit: iris, tally, then the world map and the next level";
        s.min_fade_pairs = 30;
        v.push_back(s);
    }
    {
        Scenario s{"level_exit_dark", Game::DirectStart{0, false}, plain, ms(60'000),
                   at_times({{15000, [](Game& g, Keys&) { poke_lights_off(g); }},
                             {18000, [](Game& g, Keys&) { g.debug_state().per_life.outcome.level_end = LevelEnd::Exit; }}})};
        s.combo = true;
        s.note = "exit from a darkened level: the lights-on request of LevelTransitionStart fades during the iris";
        s.min_fade_pairs = 30;
        v.push_back(s);
    }
    {
        Scenario s{"game_over", Game::DirectStart{0, false}, plain, ms(75'000),
                   at_times({{15000, [](Game&, Keys& k) { k.tap(Key::F2, 5); }}})};
        s.note = "give up (F2): the game over screen, its fade, the front end again";
        v.push_back(s);
    }
    {
        Scenario s{"intro_picture", Game::DirectStart{0, false}, plain, ms(60'000),
                   at_times({{15000, [](Game& g, Keys& k) {
                                  k.hold(Key::Ctrl);
                                  k.hold(Key::Alt);
                                  k.hold(Key::E);
                                  k.tap(Key::F2, 6);
                                  (void)g;
                              }},
                             {22000, [](Game&, Keys& k) {
                                  k.release(Key::Ctrl);
                                  k.release(Key::Alt);
                                  k.release(Key::E);
                              }},
                             {24000, [](Game&, Keys& k) { k.tap(Key::Space, 6); }}})};
        s.note = "game over with Ctrl+Alt+E held: the 640x480 intro picture";
        v.push_back(s);
    }
    {
        Scenario s{"ending", Game::DirectStart{0, false}, plain, ms(50'000),
                   at_times({{15000, [](Game& g, Keys&) { g.debug_state().per_life.outcome.game_end = GameEnd::Ending; }},
                             {24000, [](Game&, Keys& k) { k.tap(Key::Space, 6); }}})};
        s.note = "EndSignal FFh: THEEND picture, its fade-in and fade-out";
        s.min_fade_pairs = 20;
        v.push_back(s);
    }
    {
        Scenario s{"castle", Game::DirectStart{8, false}, plain, ms(30'000), nothing()};
        s.note = "level 8 in beginner mode: the CASTLE picture";
        v.push_back(s);
    }
    {
        GameConfig nofade;
        nofade.fades = false;
        Scenario s{"fades_disabled", std::nullopt, nofade, ms(40'000), menu_to_game()};
        s.note = "OptionBits bit 0 clear: the picture screens' fades are instantaneous";
        s.no_fades_expected = true;
        v.push_back(s);
    }
    {
        GameConfig late;
        late.clock_year = 1996;
        Scenario s{"late_year", std::nullopt, late, ms(20'000), at_times({{2000, [](Game&, Keys& k) { k.tap(Key::Space, 6); }}})};
        s.note = "clock year 1996: the late-year credits page before TITUS";
        v.push_back(s);
    }
    return v;
}

// ---- the hard cases on synthetic scenes (no game data needed) ---------------------------------------------

Scene black_scene(assets::Rgb6 c0, PaletteChange change, bool blank = false) {
    Scene s;
    s.kind = SceneKind::Screen;
    s.screen.kind = ScreenKind::Black;
    s.palette[0] = c0;
    s.palette_change = change;
    s.blank = blank;
    return s;
}

u32 first_pixel(render::Presenter& p, LogicalTime now, const render::PresenterSettings& s) {
    render::RgbFrame out;
    p.render(now, s, out);
    return out.xrgb.empty() ? 0 : out.xrgb[0];
}

void synthetic() {
    current_scenario = "synthetic";
    const render::PresenterAssets none{};
    const assets::Rgb6 dark{0, 0, 0}, bright{40, 20, 10};
    const LogicalTime d = render::kPresentationDelay;
    render::PresenterSettings on, off;
    on.smooth_fades = true;
    off.smooth_transitions = true;   // delayed like the others, but the palette stays stepped
    const auto at = [&](std::int64_t ms_from_start, double fraction_of_interval, std::int64_t interval_ms) {
        return ms(ms_from_start) + d + LogicalDuration::from_ns(static_cast<std::int64_t>(fraction_of_interval * static_cast<double>(interval_ms) * 1e6));
    };

    // A step of 14 ms: the picture is blended in between, exact at both instants, one rounding.
    {
        render::Presenter p(none);
        p.push(black_scene(dark, PaletteChange::Cut), ms(100));
        p.push(black_scene(bright, PaletteChange::Fade), ms(114));
        if (first_pixel(p, at(100, 0, 14), on) != colour(dark)) fail("synthetic: step instant is not the faithful colour", at(100, 0, 14));
        if (first_pixel(p, at(114, 0, 14), on) != colour(bright)) fail("synthetic: end instant is not the faithful colour", at(114, 0, 14));
        if (first_pixel(p, at(100, 0.4, 14), on) != blend(dark, bright, 0.4)) fail("synthetic: midpoint is not the blend", at(100, 0.4, 14));
        if (first_pixel(p, at(100, 0.4, 14), off) != colour(dark)) fail("synthetic: smooth_fades off must stay stepped", at(100, 0.4, 14));
        if (first_pixel(p, ms(107), render::PresenterSettings{}) != colour(dark)) fail("synthetic: faithful presenter shows the older palette until the step", ms(107));
    }
    // A cut and a blank gate are held until their own instant.
    {
        render::Presenter p(none);
        p.push(black_scene(dark, PaletteChange::Cut), ms(100));
        p.push(black_scene(bright, PaletteChange::Cut), ms(114));
        if (first_pixel(p, at(100, 0.4, 14), on) != colour(dark)) fail("synthetic: a cut was blended", at(100, 0.4, 14));
        if (first_pixel(p, at(114, 0, 14), on) != colour(bright)) fail("synthetic: a cut does not arrive at its instant", at(114, 0, 14));
        render::Presenter q(none);
        q.push(black_scene(dark, PaletteChange::Cut), ms(100));
        q.push(black_scene(bright, PaletteChange::Fade, true), ms(114));
        if (first_pixel(q, at(100, 0.4, 14), on) != colour(dark)) fail("synthetic: a blank gate was blended", at(100, 0.4, 14));
        if (first_pixel(q, at(114, 0.4, 14), on) != 0xFF000000u) fail("synthetic: blank output is not black", at(114, 0.4, 14));
        render::Presenter r(none);
        r.push(black_scene(dark, PaletteChange::Cut, true), ms(100));
        r.push(black_scene(bright, PaletteChange::Fade), ms(114));
        if (first_pixel(r, at(100, 0.4, 14), on) != 0xFF000000u) fail("synthetic: fading out of a blank screen shows colour", at(100, 0.4, 14));
    }
    // An interval longer than the delay blends over its last delay only and stays continuous.
    {
        render::Presenter p(none);
        p.push(black_scene(dark, PaletteChange::Cut), ms(100));
        p.push(black_scene(bright, PaletteChange::Fade), ms(300));
        const LogicalTime before = ms(100) + ms(100) + d;   // 100 ms into a 200 ms interval, the blend starts at 300 ms - d
        if (first_pixel(p, before, on) != colour(dark)) fail("synthetic: a long interval blends too early", before);
        const LogicalTime start = ms(300);                  // t = 300 ms - delay + 0.6 of the delay
        const LogicalTime half = start + LogicalDuration::from_ns(static_cast<std::int64_t>(0.6 * static_cast<double>(d.to_ns())));
        if (first_pixel(p, half, on) != blend(dark, bright, 0.6)) fail("synthetic: a long interval's blend is not linear over the last delay", half);
        if (first_pixel(p, ms(300) + d, on) != colour(bright)) fail("synthetic: a long interval does not end at its instant", ms(300) + d);
    }
    // A push earlier than the newest one resets the history: nothing of the old pair is blended.
    {
        render::Presenter p(none);
        p.push(black_scene(dark, PaletteChange::Cut), ms(100));
        p.push(black_scene(bright, PaletteChange::Fade), ms(114));
        p.push(black_scene(dark, PaletteChange::Cut), ms(50));   // discontinuity
        if (p.history_size() != 1) fail("synthetic: an out-of-order push did not reset the history", ms(50));
        if (first_pixel(p, at(50, 0.5, 14), on) != colour(dark)) fail("synthetic: a reset presenter blended", at(50, 0.5, 14));
        p.reset();
        if (first_pixel(p, ms(200), on) != 0xFF000000u) fail("synthetic: a reset presenter shows something", ms(200));
    }
    // A fade of an entry range: the other entries stay put.
    {
        render::Presenter p(none);
        Scene a = black_scene(dark, PaletteChange::Cut), b = black_scene(dark, PaletteChange::Fade);
        a.palette[7] = b.palette[7] = bright;
        b.palette[1] = {20, 20, 20};
        p.push(a, ms(100));
        p.push(b, ms(114));
        if (first_pixel(p, at(100, 0.4, 14), on) != colour(dark)) fail("synthetic: an unchanged entry moved", at(100, 0.4, 14));
    }
    // A repeat of the picture keeps the flag of its first publication.
    {
        render::Presenter p(none);
        p.push(black_scene(dark, PaletteChange::Cut), ms(100));
        p.push(black_scene(bright, PaletteChange::Fade), ms(114));
        p.push(black_scene(bright, PaletteChange::Cut), ms(120));   // the same picture again
        if (p.history_size() != 2) fail("synthetic: a repeat created a record", ms(120));
        if (first_pixel(p, at(100, 0.4, 14), on) != blend(dark, bright, 0.4)) fail("synthetic: a repeat lost the fade flag", at(100, 0.4, 14));
    }
    // A fade with a look-ahead: an entry whose next change is three retraces away moves over all
    // of them, across the records in between, and is exact at both of its instants.
    {
        const auto ahead_scene = [&](assets::Rgb6 c0, PaletteChange change, unsigned retraces, assets::Rgb6 next, LogicalTime first_at, assets::Rgb6 other) {
            Scene s = black_scene(c0, change);
            s.palette[1] = other;   // a second entry that steps in its own right
            auto a = std::make_shared<PaletteAhead>();
            a->retraces[0] = static_cast<u16>(retraces);
            a->next[0] = next;
            a->first_at = first_at;
            if (retraces) s.palette_ahead = a;
            return s;
        };
        const LogicalTime t0 = ms(100), t1 = t0 + kRetrace, t2 = t1 + kRetrace, t3 = t2 + kRetrace;   // the ramp of entry 0 ends at t3
        render::Presenter p(none);
        p.push(ahead_scene(dark, PaletteChange::Cut, 3, bright, t1, {1, 1, 1}), t0);
        p.push(ahead_scene(dark, PaletteChange::Fade, 2, bright, t2, {2, 2, 2}), t1);
        p.push(ahead_scene(dark, PaletteChange::Fade, 1, bright, t3, {3, 3, 3}), t2);
        p.push(ahead_scene(bright, PaletteChange::Fade, 0, bright, t3, {4, 4, 4}), t3);
        const auto when = [&](double fr) { return t0 + LogicalDuration::from_ns(static_cast<std::int64_t>(fr * static_cast<double>((t3 - t0).to_ns()))) + d; };
        if (first_pixel(p, t0 + d, on) != colour(dark)) fail("synthetic: a ramp does not start at its instant", t0 + d);
        for (double fr : {0.1, 0.3, 0.4, 0.45, 0.6, 0.8, 0.95}) {
            const u32 got = first_pixel(p, when(fr), on);
            const u32 want = blend(dark, bright, fr);
            const auto near = [](u32 a, u32 b) {
                for (int sh : {16, 8, 0})
                    if (std::abs(static_cast<int>(a >> sh & 255) - static_cast<int>(b >> sh & 255)) > 1) return false;
                return true;
            };
            if (!near(got, want)) fail("synthetic: a ramp is not linear over its three retraces", when(fr));
        }
        if (first_pixel(p, when(0.45), on) == colour(dark) || first_pixel(p, when(0.45), on) == colour(bright)) fail("synthetic: a ramp stays at an endpoint inside its pass", when(0.45));
        if (first_pixel(p, t3 + d, on) != colour(bright)) fail("synthetic: a ramp does not end at its next change", t3 + d);
        if (first_pixel(p, when(0.45), off) != colour(dark)) fail("synthetic: smooth_fades off must stay stepped with a look-ahead", when(0.45));
        if (first_pixel(p, when(0.45) - d, render::PresenterSettings{}) != colour(dark)) fail("synthetic: the faithful presenter moved", when(0.45));
    }
    // The ramp of an entry starts at its own last change, not at the start of the fade.
    {
        const LogicalTime t0 = ms(100), t1 = t0 + kRetrace, t2 = t1 + kRetrace, t3 = t2 + kRetrace;
        const assets::Rgb6 mid{10, 5, 2};
        const auto sc = [&](assets::Rgb6 c0, PaletteChange change, unsigned retraces, assets::Rgb6 next, LogicalTime first_at) {
            Scene s = black_scene(c0, change);
            auto a = std::make_shared<PaletteAhead>();
            a->retraces[0] = static_cast<u16>(retraces);
            a->next[0] = next;
            a->first_at = first_at;
            s.palette_ahead = a;
            return s;
        };
        render::Presenter p(none);
        p.push(sc(dark, PaletteChange::Cut, 1, mid, t1), t0);
        p.push(sc(mid, PaletteChange::Fade, 2, bright, t2), t1);   // stepped at t1, steps again at t3
        p.push(sc(mid, PaletteChange::Fade, 1, bright, t3), t2);   // the same picture again: one record
        p.push(sc(bright, PaletteChange::Fade, 0, bright, t3), t3);
        const LogicalTime half = t1 + LogicalDuration::from_ns((t3 - t1).to_ns() * 4 / 10) + d;
        if (first_pixel(p, t1 + d, on) != colour(mid)) fail("synthetic: a stepped entry is not exact at its step", t1 + d);
        if (first_pixel(p, half, on) != blend(mid, bright, 0.4)) fail("synthetic: a ramp does not start at the entry's last change", half);
    }
}

}  // namespace

int main(int argc, char** argv) {
    synthetic();
    const char* env = std::getenv("PRE2_GAME_DATA");
    std::string dir = argc > 1 ? argv[1] : env ? env : "";
    if (dir.empty() || !std::filesystem::exists(dir)) {
        std::printf("no game data (pass a folder or set PRE2_GAME_DATA)\n");
        return failures ? 1 : 2;
    }
    std::set<std::string> only;
    for (int i = 2; i < argc; ++i) only.insert(argv[i]);

    assets::FolderSource source(dir);
    assets::AssetStore store(source);
    std::vector<assets::LevelAssets> levels;
    for (int i = 0; i < 16; ++i) levels.push_back(store.load_level(i));
    const render::SpriteSource sprites(store.assets().sprites);
    const render::PresenterAssets pa{&store.assets(), levels, &sprites};

    for (const Scenario& sc : scenarios()) {
        if (!only.empty() && !only.count(sc.name)) continue;
        std::printf("%s: %s\n", sc.name, sc.note);
        Run r{store, pa, {}};
        run_scenario(sc, r);
        const Stats& s = r.st;
        std::printf("  %ld records; %ld fade steps (longest run %d, %ld longer than the presentation delay), %ld cuts; samples: %ld (%ld fading, %ld holding a cut), "
                    "%ld step instants, %ld rate comparisons, %ld stepped (fades off), %ld combined\n",
                    s.records, s.fade_pairs, s.longest_fade_run, s.long_pairs, s.cut_changes, s.samples, s.fade_samples, s.cut_samples, s.exact, s.pair_compare,
                    s.off_samples, s.combo_samples);
        std::printf("  look-aheads: %ld records carry one, %ld entry predictions checked (%ld skipped at a cut), %ld wrong; ramps: %ld samples, %ld entry samples, %ld moving, "
                    "%ld exact at their instants, worst jump %d per mille of the linear allowance\n",
                    s.ahead_records, s.ahead_entries, s.ahead_skipped, s.ahead_wrong, s.ramp_samples, s.ramp_entry_samples, s.ramp_moving, s.ramp_exact, s.max_staircase);
        // The PRESENT title's palette morph is not governed by the option: only it still fades.
        if (sc.no_fades_expected && s.fade_outside_morph != 0) fail("fades disabled by the option, yet a fade step was published outside the PRESENT morph", LogicalTime{});
        if (s.fade_pairs < sc.min_fade_pairs) fail("fewer fade steps than expected (" + std::to_string(s.fade_pairs) + ")", LogicalTime{});
        if (s.cut_changes < sc.min_cuts) fail("fewer cuts than expected", LogicalTime{});
    }
    std::printf(failures ? "FAILED (%d)\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
