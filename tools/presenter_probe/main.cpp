// pre2-presenter-probe: development aid for the enhanced presenter (render/presenter.hpp). Runs
// a pre2::Game headless, pushes every scene with the logical time it appeared (the next timer
// tick or retrace, whichever comes first, is the granularity), checks the faithful presenter
// output against render_faithful for every push, and writes PNGs of chosen times and settings.
//
//   pre2-presenter-probe <game folder> <out folder> [scenario...]
//   scenarios: level<N> (direct start at level N, e.g. level0 level6), level<N>exit (with the exit
//   sequence forced at 16 s), frontend; default: level0 level6 level0exit frontend.
//   --trace: a line whenever the kind of picture changes.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/keys.hpp"
#include "core/logical_time.hpp"
#include "render/faithful.hpp"
#include "render/presenter.hpp"
#include "runtime/game.hpp"

using namespace pre2;

namespace {

// ---- minimal PNG (stored deflate) ---------------------------------------------------------------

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

LogicalTime ms(std::int64_t v) { return LogicalDuration::from_ns(v * 1'000'000LL); }
double secs(LogicalTime t) { return t.seconds(); }

render::PresenterSettings wide(int w) {
    render::PresenterSettings s;
    s.width = w;
    return s;
}
render::PresenterSettings smooth(int w, bool camera) {
    render::PresenterSettings s;
    s.width = w;
    s.interpolation = true;
    s.smooth_camera = camera;
    s.smooth_transitions = true;
    s.smooth_fades = true;
    return s;
}

// ---- the driver ---------------------------------------------------------------------------------

struct Shot {
    LogicalTime at;
    render::PresenterSettings settings;
    std::string name;
};

struct Driver {
    const assets::AssetStore& store;
    const render::PresenterAssets& pa;
    std::string out_dir, scenario;
    Game game;
    render::Presenter presenter;
    std::vector<Shot> shots;
    std::map<std::string, std::vector<u32>> kept;   // written pictures by name
    // Pixels that differ between two written pictures of equal size (-1: missing).
    long diff(const std::string& a, const std::string& b) const {
        const auto x = kept.find(a), y = kept.find(b);
        if (x == kept.end() || y == kept.end() || x->second.size() != y->second.size()) return -1;
        long n = 0;
        for (std::size_t i = 0; i < x->second.size(); ++i) n += x->second[i] != y->second[i];
        return n;
    }
    long pushes = 0, mismatches = 0;
    bool poke_exit = false;   // set LevelEndMode = 1 at the next tick (Game::Options observer)
    render::IndexedFrame faithful;
    std::vector<u32> expect;
    render::RgbFrame got;

    Driver(const assets::AssetStore& s, const render::PresenterAssets& a, std::string dir, std::string name, Game::Options options)
        : store(s), pa(a), out_dir(std::move(dir)), scenario(std::move(name)), game(s, GameConfig{}, std::move(options)), presenter(a) {
        push();
    }

    void push() {
        const Scene& scene = game.scene();
        presenter.push(scene, game.now());
        ++pushes;
        // Faithful equality: default settings, rendered for the time of this push.
        render::RenderAssets ra{pa.game, scene.level < pa.levels.size() ? &pa.levels[scene.level] : nullptr, pa.sprites};
        render::render_faithful(scene, ra, faithful);
        expect.resize(faithful.pixels.size());
        render::to_xrgb(faithful, expect);
        presenter.render(game.now(), render::PresenterSettings{}, got);
        if (got.width != faithful.width || got.height != faithful.height || got.xrgb != expect) {
            if (++mismatches <= 5) std::printf("  faithful mismatch at t=%.4f s\n", secs(game.now()));
        }
    }
    // Runs to the next timer tick or retrace and pushes the scene.
    void step() {
        const Scheduler& sc = game.scheduler();
        const LogicalTime next = std::min(sc.next_timer_tick, sc.next_retrace);
        game.advance(next - game.now());
        game.take_audio();
        push();
        for (std::size_t i = 0; i < shots.size();) {
            if (shots[i].at <= game.now()) {
                shoot(shots[i]);
                shots.erase(shots.begin() + static_cast<std::ptrdiff_t>(i));
            } else {
                ++i;
            }
        }
    }
    void key(Key k, bool down) {
        game.key_event(k, down);
        push();
    }
    void shoot(const Shot& s) {
        render::RgbFrame f;
        presenter.render(s.at, s.settings, f);
        write(s.name, f, s.at);
    }
    void write(const std::string& name, const render::RgbFrame& f) { write(name, f, game.now()); }
    void write(const std::string& name, const render::RgbFrame& f, LogicalTime at) {
        kept[name] = f.xrgb;
        const std::string path = out_dir + "/" + scenario + "_" + name + ".png";
        if (!write_png(path, f.width, f.height, f.xrgb)) std::fprintf(stderr, "cannot write %s\n", path.c_str());
        std::printf("  %-44s t=%8.4f s  %4dx%d\n", (scenario + "_" + name + ".png").c_str(), secs(at), f.width, f.height);
    }
    void shot_at(LogicalTime at, const render::PresenterSettings& s, const std::string& name) { shots.push_back(Shot{at, s, name}); }

    // A line whenever what kind of picture is shown changes (--trace).
    bool tracing = false;
    std::string last_trace;
    void trace(const Scene& s) {
        if (!tracing) return;
        int lum = 0;
        for (int i = 0; i < 16; ++i) lum += s.palette[static_cast<std::size_t>(i)].r + s.palette[static_cast<std::size_t>(i)].g;
        char line[200];
        std::snprintf(line, sizeof line, "kind %d surface %d trans %d/%d blank %d lum %d level %d room %d cut %d", static_cast<int>(s.kind),
                      static_cast<int>(s.game.surface), static_cast<int>(s.transition.kind), s.transition.step, s.blank ? 1 : 0,
                      lum > 0 ? 1 : 0, s.level, s.game.room, static_cast<int>(s.game.camera_cut));
        if (line != last_trace) std::printf("    %8.4f s  %s  cam %d,%d\n", secs(game.now()), line, s.game.camera_x, s.game.camera_y);
        last_trace = line;
    }
};

// Tracks the first push time of each distinct simulation view and of each transition step, to
// place shots inside intervals.
struct Intervals {
    u32 frame = ~0u, step = ~0u, epoch = ~0u;
    LogicalTime view_at{};
    TransitionKind kind = TransitionKind::None;
    u16 tstep = 0xFFFF;
    LogicalTime step_at{};
};

void gameplay(Driver& d, int level) {
    // Into the level, then run right with jumps; F1 (lose a life) late for the death wipe and
    // the respawn reveal.
    const LogicalTime run_from = ms(11500), run_to = ms(23000), f1_at = ms(24000), end = ms(33000);
    const bool exit = d.scenario.find("exit") != std::string::npos;
    bool running = false, f1 = exit, jump = false, exit_poked = false;
    Intervals iv;
    bool mid_done = false, reveal_done = false, wipe_done = false, iris_done = false, fixed_done = false;
    int jumps = 0, smooth_shots = 0, map_x = -9999, map_y = -9999;
    bool map_done = false;
    LogicalTime map_at{};
    render::RgbFrame smooth_cam;
    while (d.game.now() < end) {
        const LogicalTime now = d.game.now();
        if (!running && now >= run_from && now < run_to) {
            d.key(Key::Right, true);
            running = true;
        }
        if (running && now >= run_to) {
            d.key(Key::Right, false);
            running = false;
        }
        if (running) {
            const int phase = static_cast<int>((secs(now) - secs(run_from)) / 0.9);
            if (phase > jumps && !jump) {
                d.key(Key::Up, true);
                jump = true;
            } else if (jump && phase > jumps && secs(now) - secs(run_from) - phase * 0.9 > 0.35) {
                d.key(Key::Up, false);
                jump = false;
                jumps = phase;
            }
        }
        if (!f1 && now >= f1_at) {
            d.key(Key::F1, true);
            f1 = true;
        }
        if (f1 && now >= f1_at + ms(150) && now < f1_at + ms(170)) d.key(Key::F1, false);
        if (exit && !exit_poked && now >= ms(16000)) {
            d.poke_exit = true;
            exit_poked = true;
        }
        d.step();
        const Scene& s = d.game.scene();
        const LogicalTime t = d.game.now();
        d.trace(s);
        // The smooth camera integrates over the rendered times: render it at every step while
        // running (about 143 Hz) and keep two pictures, with the plain interpolated one beside.
        if (running && t >= run_from + ms(2000)) {
            d.presenter.render(t, smooth(468, true), smooth_cam);
            const double since = secs(t) - secs(run_from);
            if ((since >= 4.0 && smooth_shots == 0) || (since >= 7.0 && smooth_shots == 1)) {
                const std::string n = "smoothcam_468_run" + std::to_string(smooth_shots);
                d.write(n, smooth_cam);
                render::RgbFrame plain;
                d.presenter.render(t, smooth(468, false), plain);
                d.write("interp_468_run" + std::to_string(smooth_shots), plain);
                ++smooth_shots;
            }
        }
        // World-map scroll (the direct start shows the map first): one mid-step picture.
        if (s.kind == SceneKind::Screen && s.transition.kind == TransitionKind::MapScroll) {
            if (s.transition.centre_x != map_x || s.transition.centre_y != map_y) {
                if (!map_done && t >= ms(3000) && map_at.sec + map_at.frac > 0) {
                    const LogicalTime mid = map_at + render::kPresentationDelay + LogicalDuration::from_units(((t - map_at).sec * kUnitsPerSecond + (t - map_at).frac) / 2);
                    d.shot_at(map_at, render::PresenterSettings{}, "mapscroll_end_320");
                    d.shot_at(mid, smooth(468, false), "mapscroll_mid_468");
                    d.shot_at(mid, smooth(320, false), "mapscroll_mid_320");
                    d.shot_at(t, render::PresenterSettings{}, "mapscroll_next_320");
                    map_done = true;
                }
                map_x = s.transition.centre_x;
                map_y = s.transition.centre_y;
                map_at = t;
            }
        }
        // Interval bookkeeping.
        if (s.kind == SceneKind::Gameplay && (s.sim_frame != iv.frame || s.sim_step != iv.step || s.level_epoch != iv.epoch)) {
            const LogicalTime prev = iv.view_at;
            const bool ordinary = s.transition.kind == TransitionKind::None && s.game.world_valid();
            iv.frame = s.sim_frame;
            iv.step = s.sim_step;
            iv.epoch = s.level_epoch;
            iv.view_at = t;
            if (!mid_done && ordinary && t >= ms(14000)) {
                // alpha 0.5 between the previous view and this one, plus the endpoints.
                const LogicalTime mid = prev + render::kPresentationDelay + LogicalDuration::from_units(((t - prev).sec * kUnitsPerSecond + (t - prev).frac) / 2);
                d.shot_at(prev + render::kPresentationDelay, smooth(320, false), "interp_320_alpha0");
                d.shot_at(mid, smooth(320, false), "interp_320_alpha05");
                d.shot_at(t + render::kPresentationDelay, smooth(320, false), "interp_320_alpha1");
                d.shot_at(mid, smooth(468, false), "interp_468_alpha05");
                d.shot_at(mid, smooth(468, true), "smoothcam_468_alpha05");
                d.shot_at(prev, render::PresenterSettings{}, "faithful_320");
                d.shot_at(prev, wide(356), "wide_356");
                d.shot_at(prev, wide(468), "wide_468");
                render::PresenterSettings m = wide(468);
                m.backdrop = render::BackdropPolicy::Mirror;
                d.shot_at(prev, m, "wide_468_mirror");
                render::PresenterSettings st = wide(468);
                st.backdrop = render::BackdropPolicy::Stretch;
                st.hud = render::HudLayout::Centre;
                d.shot_at(prev, st, "wide_468_stretch_hudcentre");
                d.shot_at(prev, wide(640), "wide_640");
                mid_done = true;
            }
            if (!fixed_done && ordinary && s.game.room) {
                d.shot_at(t, wide(468), "room_468");
                fixed_done = true;
            }
        }
        // Transition steps: endpoint and mid-step shots.
        if (s.transition.kind != iv.kind || s.transition.step != iv.tstep) {
            const TransitionKind pk = iv.kind;
            const u16 ps = iv.tstep;
            const LogicalTime pat = iv.step_at;
            iv.kind = s.transition.kind;
            iv.tstep = s.transition.step;
            iv.step_at = t;
            const bool next_step = pk == s.transition.kind && s.transition.step == ps + 1;
            const LogicalTime mid = pat + render::kPresentationDelay + LogicalDuration::from_units(((t - pat).sec * kUnitsPerSecond + (t - pat).frac) / 2);
            const auto both = [&](const char* tag) {
                const std::string n = tag + std::to_string(ps);
                d.shot_at(pat, render::PresenterSettings{}, n + "_end_320");
                d.shot_at(pat, wide(468), n + "_end_468");
                d.shot_at(mid, smooth(320, false), n + "_mid_320");
                d.shot_at(mid, smooth(468, false), n + "_mid_468");
            };
            if (next_step && pk == TransitionKind::ColumnReveal && ps == 4 && !reveal_done) {
                both("reveal");
                reveal_done = true;
            }
            if (next_step && pk == TransitionKind::StaggeredBlocks && ps == 4 && s.game.world_valid() && !wipe_done) {
                both("wipe");
                wipe_done = true;
            }
            if (pk == TransitionKind::Iris && s.transition.kind == TransitionKind::Iris && s.transition.step > ps && ps >= 120 && !iris_done) {
                d.shot_at(pat, render::PresenterSettings{}, "iris_end_320");
                d.shot_at(pat, wide(468), "iris_end_468");
                d.shot_at(mid, smooth(320, false), "iris_mid_320");
                d.shot_at(mid, smooth(468, false), "iris_mid_468");
                iris_done = true;
            }
        }
    }
    (void)level;
    for (const char* tag : {"mapscroll", "reveal4", "wipe4", "iris", "interp_320_alpha05"}) {
        const std::string base = tag;
        if (base == "interp_320_alpha05") {
            std::printf("  %s differs from alpha0 in %ld, from alpha1 in %ld pixels\n", tag, d.diff(base, "interp_320_alpha0"),
                        d.diff(base, "interp_320_alpha1"));
            continue;
        }
        std::printf("  %s_mid_320 differs from %s_end_320 in %ld pixels\n", tag, tag, d.diff(base + "_mid_320", base + "_end_320"));
    }
    // Remaining shots whose time has passed.
    for (const Shot& s : d.shots)
        if (s.at <= d.game.now()) d.shoot(s);
}

void frontend(Driver& d) {
    const LogicalTime end = ms(30000);
    Intervals iv;
    int fades = 0;
    const std::int64_t stills[] = {1500, 4000, 7000, 10000, 13000, 16000, 20000, 25000};
    for (std::int64_t t : stills) d.shot_at(ms(t), wide(468), "still_" + std::to_string(t) + "ms_468");
    for (std::int64_t t : stills) d.shot_at(ms(t), render::PresenterSettings{}, "still_" + std::to_string(t) + "ms_320");
    while (d.game.now() < end) {
        d.step();
        const Scene& s = d.game.scene();
        const LogicalTime t = d.game.now();
        if (s.transition.kind != iv.kind || s.transition.step != iv.tstep) {
            const TransitionKind pk = iv.kind;
            const u16 ps = iv.tstep;
            const LogicalTime pat = iv.step_at;
            iv.kind = s.transition.kind;
            iv.tstep = s.transition.step;
            iv.step_at = t;
            if (pk == TransitionKind::PaletteFade && s.transition.kind == pk && s.transition.step == ps + 1 && ps == 8 && fades < 3) {
                const LogicalTime mid = pat + render::kPresentationDelay + LogicalDuration::from_units(((t - pat).sec * kUnitsPerSecond + (t - pat).frac) / 2);
                const std::string n = "fade" + std::to_string(fades) + "_step" + std::to_string(ps);
                d.shot_at(pat, render::PresenterSettings{}, n + "_end_320");
                d.shot_at(mid, smooth(468, false), n + "_mid_468");
                ++fades;
            }
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <game folder> <out folder> [level<N>|level<N>exit|frontend...] [--trace]\n", argv[0]);
        return 2;
    }
    try {
        assets::FolderSource source(argv[1]);
        assets::AssetStore store(source);
        std::vector<assets::LevelAssets> levels;
        for (int i = 0; i < 16; ++i) levels.push_back(store.load_level(i));
        const render::SpriteSource sprites(store.assets().sprites);
        const render::PresenterAssets pa{&store.assets(), levels, &sprites};
        std::vector<std::string> names;
        bool trace = false;
        for (int i = 3; i < argc; ++i) {
            if (std::string(argv[i]) == "--trace") trace = true;
            else names.push_back(argv[i]);
        }
        if (names.empty()) names = {"level0", "level6", "level0exit", "frontend"};
        long bad = 0;
        for (const std::string& name : names) {
            Game::Options options;
            if (name.rfind("level", 0) == 0) options.direct_start = Game::DirectStart{static_cast<u8>(std::atoi(name.c_str() + 5)), false};
            std::printf("%s\n", name.c_str());
            // Tooling poke: the exit sequence on demand (the state a reached level exit leaves).
            auto self = std::make_shared<Driver*>(nullptr);
            options.observer = [self](const FlowEvent& e, const Game&) {
                Driver* p = *self;
                if (p && p->poke_exit && e.kind == FlowEventKind::TickBegin) {
                    p->game.debug_state().per_life.level_end_mode = 1;
                    p->poke_exit = false;
                }
            };
            Driver d(store, pa, argv[2], name, std::move(options));
            *self = &d;
            d.tracing = trace;
            if (name.rfind("level", 0) == 0)
                gameplay(d, std::atoi(name.c_str() + 5));
            else if (name == "frontend")
                frontend(d);
            std::printf("  %ld pushes, %ld faithful mismatches\n", d.pushes, d.mismatches);
            bad += d.mismatches;
        }
        return bad ? 1 : 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
