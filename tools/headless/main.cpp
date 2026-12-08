// pre2-headless: the native side of the offline oracle (verification/README.md "Guidance for the
// native-side dumper and runner") and a picture dumper.
//
//   pre2-headless --data DIR --scenario X.scn --trace OUT [--trace-level brief|full]
//                 [--full-from S:T] [--ref REF.trace] [--ppm-dir D --ppm-every K]
//   pre2-headless --data DIR --level N [--expert] --ticks T [--no-input] --ppm-dir D --ppm-every K
//   pre2-headless --data DIR --from-start --seconds S --ppm-dir D --ppm-every K
//
// Runs the real Game (runtime/game.hpp) on logical time only. The scenario starts with
// Game::Options::direct_start (start new/code/poke) or through the real start-up and front end
// (start demo); pokes, the SlowTickCount pin and the scheduled keys are applied at each tick
// begin; the trace is written from GameState through a reconstructed DATA image (ds_image.hpp).
// No game logic lives here.
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/keys.hpp"
#include "core/trap.hpp"
#include "ds_image.hpp"
#include "labels.hpp"
#include "png.hpp"
#include "render/faithful.hpp"
#include "runtime/game.hpp"
#include "scenario.hpp"
#include "trace.hpp"

using namespace pre2;
using namespace pre2::headless;

namespace {

constexpr std::int64_t kMs = 1'000'000;   // ns

struct Options {
    std::string data;
    std::string scenario;
    std::string trace;
    std::string ref;
    bool full = false;
    bool nested_full = false;   // N records carry every section (--nested-full)
    int full_seg = -1, full_tick = 0;
    std::string ppm_dir;
    int ppm_every = 0;
    int level = -1;
    bool expert = false;
    int ticks = 0;
    bool no_input = false;
    bool from_start = false;
    double seconds = 0;
};

[[noreturn]] void usage() {
    std::fprintf(stderr,
                 "usage: pre2-headless --data DIR --scenario X.scn --trace OUT [--trace-level brief|full]\n"
                 "                     [--full-from S:T] [--ref REF.trace] [--ppm-dir D --ppm-every K]\n"
                 "       pre2-headless --data DIR --level N [--expert] --ticks T [--no-input] --ppm-dir D --ppm-every K\n"
                 "       pre2-headless --data DIR --from-start --seconds S --ppm-dir D --ppm-every K\n");
    std::exit(2);
}

// SlowTickCount@begin of every T record of the reference trace (README "Pinning SlowTickCount").
std::map<std::pair<int, int>, u16> read_pins(const std::string& path) {
    std::map<std::pair<int, int>, u16> pins;
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot read " + path);
    std::string line;
    while (std::getline(f, line)) {
        if (line.size() < 4 || line[0] != 'T') continue;
        const auto k1 = line.find(' ', 2);
        if (k1 == std::string::npos || line.compare(k1 + 1, 5, "core ") != 0) continue;
        int seg = 0, tick = 0;
        if (std::sscanf(line.c_str() + 2, "%d:%d", &seg, &tick) != 2) continue;
        const auto at = line.find("SlowTickCount@begin=");
        if (at == std::string::npos) continue;
        pins[{seg, tick}] = static_cast<u16>(std::strtoul(line.c_str() + at + 20, nullptr, 16));
    }
    return pins;
}

// The tracer's assist taps (RETURN after 3 s without a tick) land at a point that depends on its
// load and VGA bus time, which the native engine does not model. With --ref they are pinned: a
// record whose LastScanCode turns 1Ch (press) or 9Ch (release) without RETURN in the scheduled key
// set receives that byte as an IRQ1 right after the record before it ("TAG KEY" -> codes). A tap
// that reaches the first game-over frame is delivered at RunGameOverScreen's load instead (the
// tracer delivers it inside PageInResource(0Bh), after TryShowIntroKeyed and the music load).
struct AssistPin {
    std::vector<u8> codes;
};
std::map<std::string, AssistPin> read_assist_pins(const std::string& path) {
    std::map<std::string, AssistPin> pins;
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot read " + path);
    std::string line, prev_id;
    unsigned prev_code = 0;
    bool pressed = false;
    while (std::getline(f, line)) {
        if (line.size() < 4 || (line[0] != 'T' && line[0] != 'N' && line[0] != 'P')) continue;
        std::istringstream in(line);
        std::string tag, key, section, keys;
        in >> tag >> key >> section;
        if (section != "input") continue;
        in >> keys;
        const auto at = line.find("LastScanCode=");
        if (at == std::string::npos) continue;
        const unsigned code = static_cast<unsigned>(std::strtoul(line.c_str() + at + 13, nullptr, 16));
        const bool scheduled = keys.find("1C") != std::string::npos;
        const std::string id = tag + " " + key;
        if (!prev_id.empty() && !scheduled && code != prev_code) {
            AssistPin& pin = pins[id];
            if (code == 0x1C) {
                pin.codes.push_back(0x1C);
                pressed = true;
            } else if (code == 0x9C) {
                if (!pressed) pin.codes.push_back(0x1C);
                pin.codes.push_back(0x9C);
                pressed = false;
            }
        }
        prev_id = id;
        prev_code = code;
    }
    return pins;
}

class Runner {
public:
    Runner(const assets::AssetStore& store, const Options& opt, Scenario sc)
        : store_(store), opt_(opt), sc_(std::move(sc)), sprites_(store.assets().sprites) {}

    int run();

private:
    // ---- observation ----
    void on_event(const FlowEvent& e);
    void tick_begin();
    void record(char tag, const std::string& key, bool nested);
    void marker(const char* fmt, ...);
    void stop(const char* reason);
    std::string tick_key() const { return std::to_string(seg_) + ":" + std::to_string(tick_); }
    const assets::LevelAssets* level_assets(unsigned level);
    void picture(const std::string& name);

    // ---- driving ----
    void tap(Key k, std::int64_t now);
    void service(std::int64_t now);
    void add_load(int slot);
    void load_service(int slot);
    bool assist_due(std::int64_t ref_now) const;

    const assets::AssetStore& store_;
    const Options& opt_;
    Scenario sc_;
    render::SpriteSource sprites_;
    std::map<unsigned, std::unique_ptr<assets::LevelAssets>> levels_;
    std::unique_ptr<Game> game_;
    std::FILE* out_ = nullptr;
    std::unique_ptr<TraceWriter> tw_;
    std::map<std::pair<int, int>, u16> pins_;
    std::map<std::string, AssistPin> assist_pins_;
    DsImage ds_;
    TraceInput in_;
    std::vector<AudioCommand> audio_;

    int seg_ = -1, tick_ = -1, total_ = 0;
    bool pending_level_start_ = false, gameplay_started_ = false, in_tick_ = false, stopped_ = false;
    bool front_end_done_ = false;
    int ctx_ = 0;                       // 0 main tick, 1 cave, 2 UpdateLevelState
    SequenceKind last_nested_ = SequenceKind::None;
    std::string nested_kind_;
    int nested_n_ = 0;
    std::string saved_kind_;
    int saved_n_ = 0;
    std::int64_t now_ns_ = 0;
    std::int64_t last_tick_ns_ = -1;      // on the tracer's clock (logical time + ref_load_ns_)
    std::int64_t ref_load_ns_ = 0;        // the tracer's load time so far (native machine.c load_time)
    bool load_window_ = false;            // a load happened since the last service check
    std::int64_t last_assist_ns_ = 0;
    std::int64_t last_boot_tap_ns_ = -1;
    int pause_stage_ = 0;
    std::int64_t pause_t_ = 0;
    struct Pending {
        std::int64_t at;
        Key key;
        bool down;
    };
    std::vector<Pending> keys_;
    int pictures_ = 0;
};

const assets::LevelAssets* Runner::level_assets(unsigned level) {
    if (level >= kLevelCount) return nullptr;
    auto& p = levels_[level];
    if (!p) p = std::make_unique<assets::LevelAssets>(store_.load_level(static_cast<int>(level)));
    return p.get();
}

void Runner::marker(const char* fmt, ...) {
    if (stopped_ || !out_) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    std::fprintf(out_, "L %d:%d %s\n", seg_, tick_, buf);
}

void Runner::stop(const char* reason) {
    if (stopped_) return;
    marker("end reason=%s ticks=%d", reason, total_);
    stopped_ = true;
}

void Runner::record(char tag, const std::string& key, bool nested) {
    if (!tw_) {
        audio_.clear();
        return;
    }
    if (auto it = assist_pins_.find(std::string(1, tag) + " " + key); it != assist_pins_.end()) {
        for (u8 code : it->second.codes) game_->debug_keyboard_byte(code);
    }
    const GameState& s = game_->state();
    build_ds_image(s, level_assets(s.level.loaded_level), ds_);
    in_.ds = &ds_;
    in_.st = &s;
    in_.audio = &audio_;
    const bool full = opt_.full || (opt_.full_seg >= 0 && (seg_ > opt_.full_seg || (seg_ == opt_.full_seg && tick_ >= opt_.full_tick)));
    tw_->record(tag, key, in_, nested && !opt_.nested_full, full);
    audio_.clear();
}

void Runner::tick_begin() {
    GameState& s = game_->debug_state();
    if (pending_level_start_) {
        pending_level_start_ = false;
        ++seg_;
        tick_ = -1;
        if (sc_.max_segments && seg_ >= sc_.max_segments) {
            stop("max-segments");
            return;
        }
        marker("levelstart CurrentLevel=%02X ExpertMode=%02X DemoPlayback=%02X Lives=%02X ScoreHigh=%04X ScoreLow=%04X",
               s.game.current_level, s.game.expert_mode, s.input_log.demo_playback, s.game.lives, s.game.score_high,
               s.game.score_low);
    }
    if (sc_.max_ticks && total_ >= sc_.max_ticks) {
        stop("max-ticks");
        return;
    }
    ++tick_;
    ++total_;
    last_tick_ns_ = now_ns_ + ref_load_ns_;
    for (const Poke& p : sc_.pokes) {
        if (p.seg != seg_ || p.tick != tick_) continue;
        const int w = poke_label(s, p.label, p.value, p.width);
        marker("poke %s=%0*X", p.label.c_str(), 2 * w, static_cast<unsigned>(p.value));
    }
    if (auto it = pins_.find({seg_, tick_}); it != pins_.end()) s.clocks.slow_tick_count = it->second;
    in_.slow_begin = s.clocks.slow_tick_count;
    std::array<u8, 128> want{};
    if (!s.input_log.demo_playback) want = scenario_keys(sc_, seg_, tick_);
    for (int c = 2; c < 128; ++c)
        if (!want[static_cast<std::size_t>(c)] && game_->state().input.key_down_table[static_cast<std::size_t>(c)])
            game_->debug_keyboard_byte(static_cast<u8>(c | 0x80));
    for (int c = 2; c < 128; ++c)
        if (want[static_cast<std::size_t>(c)] && !game_->state().input.key_down_table[static_cast<std::size_t>(c)])
            game_->debug_keyboard_byte(static_cast<u8>(c));
    in_.held = want;
    if (want[0x19]) {
        pause_stage_ = 1;
        pause_t_ = now_ns_;
    }
    in_tick_ = true;
    ctx_ = 0;
    in_.dots_valid = false;
}

const char* sequence_name(SequenceKind k) {
    switch (k) {
    case SequenceKind::Bounce: return "bounce";
    case SequenceKind::Exit: return "exit";
    case SequenceKind::Cave: return "cave";
    case SequenceKind::GameOver: return "gameover";
    case SequenceKind::None: break;
    }
    return "?";
}

const char* path_name(LevelPath p) {
    switch (p) {
    case LevelPath::Exit: return "exit";
    case LevelPath::Warp: return "warp";
    case LevelPath::WarpReturn: return "warpreturn";
    case LevelPath::Respawn: return "respawn";
    case LevelPath::LifeLost: return "lifelost";
    case LevelPath::Ending: return "ending";
    case LevelPath::None: break;
    }
    return nullptr;
}

void Runner::on_event(const FlowEvent& e) {
    now_ns_ = game_->now().to_ns();
    const GameState& s = game_->state();
    switch (e.kind) {
    case FlowEventKind::LevelStart:
        if (!stopped_) {
            pending_level_start_ = true;
            gameplay_started_ = true;
        }
        break;
    case FlowEventKind::TickBegin:
        if (!stopped_) tick_begin();
        break;
    case FlowEventKind::EffectParticles:
        if (in_tick_ && ctx_ == 0) {
            in_.dots = s.life.chain_dots;
            in_.dots_valid = true;
        }
        break;
    case FlowEventKind::SequenceBegin:
        if (e.sequence == SequenceKind::GameOver) {
            // RunGameOverScreen: PageInResource(0Bh) loads GAMEOVER.SQZ (not in a demo).
            if (s.input_log.demo_playback == 0) load_service(0x0B);

            if (stopped_ || !in_tick_) break;
            saved_kind_ = nested_kind_;
            saved_n_ = nested_n_;
            nested_kind_ = "gameover";
            nested_n_ = 0;
            last_nested_ = e.sequence;
            break;
        }
        if (stopped_ || !in_tick_) break;
        if (e.sequence == SequenceKind::Cave) {
            ctx_ = 1;
            nested_kind_ = "cave";
            nested_n_ = 0;
        } else if (const char* p = path_name(e.path)) {
            marker("sequence kind=%s", p);
            record('P', tick_key(), false);
            ctx_ = 2;
            nested_kind_ = sequence_name(e.sequence);
            nested_n_ = 0;
        }
        last_nested_ = e.sequence;
        break;
    case FlowEventKind::NestedFrameEnd: {
        if (stopped_ || !in_tick_ || ctx_ == 0) break;
        if (e.sequence == SequenceKind::GameOver && last_nested_ != SequenceKind::GameOver) {
            saved_kind_ = nested_kind_;
            saved_n_ = nested_n_;
            nested_kind_ = "gameover";
            nested_n_ = 0;
        }
        last_nested_ = e.sequence;
        const std::string k = tick_key() + "/" + nested_kind_ + ":" + std::to_string(nested_n_++);
        record('N', k, true);
        if (opt_.ppm_every > 0 && (nested_n_ - 1) % opt_.ppm_every == 0) picture(k);
        break;
    }
    case FlowEventKind::LevelEnd:
        if (stopped_ || !in_tick_) break;
        marker("levelend ax=%04X CurrentLevel=%02X Lives=%02X ScoreHigh=%04X ScoreLow=%04X", e.ax, s.game.current_level,
               s.game.lives, s.game.score_high, s.game.score_low);
        record('T', tick_key(), false);
        if (opt_.ppm_every > 0 && tick_ % opt_.ppm_every == 0) picture(tick_key());
        in_tick_ = false;
        ctx_ = 0;
        break;
    case FlowEventKind::Respawn:
        if (stopped_ || !in_tick_) break;
        marker("respawn");
        ctx_ = 0;
        break;
    case FlowEventKind::TickEnd:
        if (stopped_ || !in_tick_) break;
        record('T', tick_key(), false);
        if (opt_.ppm_every > 0 && tick_ % opt_.ppm_every == 0) picture(tick_key());
        in_tick_ = false;
        ctx_ = 0;
        break;
    case FlowEventKind::FrontEndEntry:
        if (!stopped_ && gameplay_started_ && sc_.stop_at_frontend) stop("frontend");
        break;
    case FlowEventKind::FrontEndExit:
        if (stopped_) break;
        if (sc_.start == StartKind::Poke && !gameplay_started_)
            marker("frontend-poke CurrentLevel=%02X ExpertMode=%02X", sc_.level, sc_.expert);
        marker("frontend-exit CurrentLevel=%02X ExpertMode=%02X DemoPlayback=%02X", s.game.current_level, s.game.expert_mode,
               s.input_log.demo_playback);
        front_end_done_ = true;
        audio_.clear();
        // Without --ref (picture mode), the assist also runs before the first tick, so that a
        // beginner start of level 8 or 9 gets past the CASTLE picture (it waits for a key).
        if (opt_.ref.empty() && last_tick_ns_ < 0) last_tick_ns_ = now_ns_ + ref_load_ns_;
        break;
    }
}

void Runner::picture(const std::string& name) {
    if (opt_.ppm_dir.empty()) return;
    const Scene& sc = game_->scene();
    render::RenderAssets ra;
    ra.game = &store_.assets();
    ra.level = level_assets(sc.level < kLevelCount ? sc.level : 0);
    ra.sprites = &sprites_;
    render::IndexedFrame frame;
    render::render_faithful(sc, ra, frame);
    std::string file = name;
    for (char& c : file)
        if (c == ':' || c == '/') c = '_';
    const std::string path = opt_.ppm_dir + "/" + sc_.name + "_" + file + ".png";
    std::vector<u32> xrgb(static_cast<std::size_t>(frame.width) * static_cast<std::size_t>(frame.height));
    render::to_xrgb(frame, xrgb);
    if (!write_png(path, frame.width, frame.height, xrgb)) std::fprintf(stderr, "cannot write %s\n", path.c_str());
    ++pictures_;
}

// The tracer's machine charges every file load 30 ms per open and 10 us per byte read (native
// machine.c load_time), which the native engine does not model; the assist service runs on that
// clock. The disk loads after the front end: ActivateResourceSlot (SONG_BEGIN) and the game-over
// picture.
void Runner::add_load(int slot) {
    std::error_code ec;
    const auto bytes = std::filesystem::file_size(std::filesystem::path(opt_.data) / assets::resource_slot_file(slot), ec);
    if (ec) return;
    ref_load_ns_ += 30 * kMs + static_cast<std::int64_t>(bytes) * 10000;
    load_window_ = true;   // load_time runs the service hook while it advances the clock
}

bool Runner::assist_due(std::int64_t ref_now) const {
    const GameState& s = game_->state();
    return opt_.ref.empty() && front_end_done_ && sc_.start != StartKind::Demo && !s.input_log.demo_playback &&
           s.flow.program != ProgramPhase::WorldMap && last_tick_ns_ >= 0 && ref_now - last_tick_ns_ >= 3000 * kMs &&
           ref_now - last_assist_ns_ >= 1200 * kMs;
}

// A load inside a step, at an observation point: the tracer's clock runs through the load with
// service points, so an assist tap that falls due inside it is delivered there (the press now, as
// an IRQ1 before the code that follows; the release 100 ms after the tap on the tracer's clock).
void Runner::load_service(int slot) {
    const std::int64_t before = now_ns_ + ref_load_ns_;
    add_load(slot);
    load_window_ = false;
    const std::int64_t after = now_ns_ + ref_load_ns_;
    if (!assist_due(after)) return;
    const std::int64_t at = std::max({before, last_tick_ns_ + 3000 * kMs, last_assist_ns_ + 1200 * kMs});
    game_->debug_keyboard_byte(0x1C);
    keys_.push_back({now_ns_ + std::max<std::int64_t>(0, at + 100 * kMs - after), Key::Enter, false});
    last_assist_ns_ = at;
}

void Runner::tap(Key k, std::int64_t now) {
    keys_.push_back({now, k, true});
    keys_.push_back({now + 100 * kMs, k, false});
}

// The tracer's service-point duties (ref_trace.c front_end_service / assist_service /
// pause_service), checked between logical-time steps of 1 ms.
void Runner::service(std::int64_t now) {
    const GameState& s = game_->state();
    if (sc_.start == StartKind::Demo && !opt_.from_start && !front_end_done_ && !gameplay_started_ && s.flow.program != ProgramPhase::FrontEnd) {
        // Boot: a RETURN tap every 1.2 s until the front end runs.
        if (last_boot_tap_ns_ < 0 || now - last_boot_tap_ns_ >= 1200 * kMs) {
            tap(Key::Enter, now);
            last_boot_tap_ns_ = now;
        }
    }
    // The tracer's service points are the timer waits and the busy-loop polls (native machine.c
    // service()); a retrace wait (status_3da, the palette fades) has none, so no tap lands there.
    const std::int64_t ref_now = now + ref_load_ns_;
    const Pace wait = game_->scheduler().waiting;
    const bool service_point = wait == Pace::Frame || wait == Pace::Turn || load_window_;
    load_window_ = false;
    if (service_point && assist_due(ref_now)) {
        tap(Key::Enter, now);
        last_assist_ns_ = ref_now;
    }
    if (pause_stage_ && in_tick_ && ctx_ == 0) {
        if (pause_stage_ == 1) {
            keys_.push_back({now, Key::P, false});
            pause_stage_ = 2;
            pause_t_ = now;
        } else if (pause_stage_ == 2 && now - pause_t_ >= static_cast<std::int64_t>(sc_.pause_ms) * kMs) {
            keys_.push_back({now, Key::P, true});
            pause_stage_ = 3;
            pause_t_ = now;
        } else if (pause_stage_ == 3 && now - pause_t_ >= 100 * kMs) {
            keys_.push_back({now, Key::P, false});
            pause_stage_ = 0;
        }
    }
}

int Runner::run() {
    if (!opt_.trace.empty()) {
        out_ = std::fopen(opt_.trace.c_str(), "w");
        if (!out_) throw std::runtime_error("cannot write " + opt_.trace);
        tw_ = std::make_unique<TraceWriter>(out_);
        std::fprintf(out_, "# pre2-headless 1\n# scenario %s\n# native pre2_definitive date=%04d-%02d-%02d\n", sc_.name.c_str(),
                     sc_.year, sc_.month, sc_.day);
        std::fprintf(out_, "# level=%s nested=%s full-from=", opt_.full ? "full" : "brief",
                     opt_.nested_full ? "full" : "brief");
        if (opt_.full_seg >= 0) std::fprintf(out_, "%d:%d\n", opt_.full_seg, opt_.full_tick);
        else std::fprintf(out_, "-\n");
    }
    if (!opt_.ref.empty()) {
        pins_ = read_pins(opt_.ref);
        assist_pins_ = read_assist_pins(opt_.ref);
    }

    GameConfig cfg;
    cfg.clock_year = static_cast<u16>(sc_.year);
    Game::Options go;
    if (sc_.start != StartKind::Demo && !opt_.from_start) {
        Game::DirectStart ds;
        ds.level = static_cast<u8>(sc_.start == StartKind::New ? 0 : sc_.level);
        ds.expert = sc_.expert != 0;
        go.direct_start = ds;
    }
    go.observer = [this](const FlowEvent& e, const Game&) { on_event(e); };
    go.audio_observer = [this](const AudioCommand& c) {
        if (c.kind == AudioCommandKind::SongBegin && front_end_done_) add_load(c.id);
        if (!stopped_) audio_.push_back(c);
    };
    const char* reason = nullptr;
    try {
        game_ = std::make_unique<Game>(store_, cfg, std::move(go));
        const LogicalDuration step = LogicalDuration::from_ns(kMs);
        const std::int64_t limit = static_cast<std::int64_t>((opt_.from_start ? opt_.seconds : sc_.max_seconds) * 1e9);
        std::int64_t next_picture = 0;
        while (!stopped_) {
            const std::int64_t now = game_->now().to_ns();
            if (now >= limit) {
                reason = "time-limit";
                break;
            }
            service(now);
            for (std::size_t i = 0; i < keys_.size();) {
                if (keys_[i].at <= now) {
                    const Pending k = keys_[i];
                    keys_.erase(keys_.begin() + static_cast<std::ptrdiff_t>(i));
                    game_->key_event(k.key, k.down);
                } else {
                    ++i;
                }
            }
            if (opt_.from_start && opt_.ppm_every > 0 && now >= next_picture) {
                picture("t" + std::to_string(now / kMs));
                next_picture = now + static_cast<std::int64_t>(opt_.ppm_every) * 41 * kMs;
            }
            game_->advance(step);
        }
    } catch (const UnreachableQuirk& q) {
        std::fprintf(stderr, "%s: TRAP at %d:%d: %s\n", sc_.name.c_str(), seg_, tick_, q.what());
        if (!stopped_) marker("end reason=trap ticks=%d", total_);
        stopped_ = true;
        if (out_) std::fclose(out_);
        return 3;
    }
    if (!stopped_ && reason) marker("end reason=%s ticks=%d", reason, total_);
    if (out_) std::fclose(out_);
    std::fprintf(stderr, "%s: %d ticks in %d segments, %.2f s logical%s\n", sc_.name.c_str(), total_, seg_ + 1,
                 game_ ? game_->now().seconds() : 0.0, pictures_ ? (", " + std::to_string(pictures_) + " pictures").c_str() : "");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const char* v = i + 1 < argc ? argv[i + 1] : nullptr;
        auto take = [&]() -> std::string {
            if (!v) usage();
            ++i;
            return v;
        };
        if (a == "--data") o.data = take();
        else if (a == "--scenario") o.scenario = take();
        else if (a == "--trace") o.trace = take();
        else if (a == "--ref") o.ref = take();
        else if (a == "--trace-level") o.full = take() == "full";
        else if (a == "--nested-full") o.nested_full = true;
        else if (a == "--full-from") {
            if (std::sscanf(take().c_str(), "%d:%d", &o.full_seg, &o.full_tick) != 2) usage();
        } else if (a == "--ppm-dir") o.ppm_dir = take();
        else if (a == "--ppm-every") o.ppm_every = std::atoi(take().c_str());
        else if (a == "--level") o.level = static_cast<int>(std::strtol(take().c_str(), nullptr, 0));
        else if (a == "--expert") o.expert = true;
        else if (a == "--ticks") o.ticks = std::atoi(take().c_str());
        else if (a == "--no-input") o.no_input = true;
        else if (a == "--from-start") o.from_start = true;
        else if (a == "--seconds") o.seconds = std::atof(take().c_str());
        else usage();
    }
    if (o.data.empty()) {
        if (const char* d = std::getenv("PRE2_GAME_DATA")) o.data = d;
    }
    if (o.data.empty() || (o.scenario.empty() && o.level < 0 && !o.from_start)) usage();
    try {
        Scenario sc;
        if (!o.scenario.empty()) {
            sc = load_scenario(o.scenario);
        } else if (o.level >= 0) {
            sc.name = "level" + std::to_string(o.level) + (o.expert ? "x" : "");
            sc.start = StartKind::Poke;
            sc.level = o.level;
            sc.expert = o.expert ? 1 : 0;
            sc.max_ticks = o.ticks;
            sc.max_segments = 1;
            if (!o.no_input) {
                Hold r;
                r.codes = {0x4D};
                Hold u;
                u.period = 24;
                u.on_from = 0;
                u.on_to = 3;
                u.codes = {0x48};
                Hold f;
                f.period = 16;
                f.on_from = 8;
                f.on_to = 9;
                f.codes = {0x39};
                sc.holds = {r, u, f};
            }
            Poke lives;
            lives.label = "Lives";
            lives.value = 9;
            sc.pokes.push_back(lives);
        } else {
            sc.name = "start";
            sc.start = StartKind::Demo;
            sc.stop_at_frontend = false;
        }
        assets::FolderSource source(o.data);
        assets::AssetStore store(source);
        Runner r(store, o, std::move(sc));
        return r.run();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "pre2-headless: %s\n", e.what());
        return 2;
    }
}
