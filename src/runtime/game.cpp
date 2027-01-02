#include "runtime/game.hpp"

#include <algorithm>
#include <utility>
#include <definitive/spatial.hpp>

#include "core/trap.hpp"
#include "game/input.hpp"
#include "game/present.hpp"

namespace pre2 {

audio::EngineAssets engine_assets(const assets::AssetStore& store) {
    const assets::GameAssets& a = store.assets();
    audio::EngineAssets e;
    e.sample_bank = std::span<const u8>(a.sound_bank);
    for (const assets::MusicTrack& t : a.music) {
        if (t.slot < 0 || t.slot >= audio::kSongSlots) continue;
        // packed left empty: the region past the decoded module reads zero (audio README).
        e.songs[static_cast<std::size_t>(t.slot)].decoded = std::span<const u8>(t.bytes);
    }
    return e;
}

audio::Command engine_command(const AudioCommand& c) {
    // SongEnd / DeviceInit carry no loader tail: the engine uses the reference constants.
    return audio::Command{static_cast<audio::CommandKind>(static_cast<u16>(c.kind)), c.id, std::nullopt};
}

namespace {

// The pan of a positioned sound effect: the source's pixel x across the simulation's view, -1 at
// the left edge to +1 at the right edge. Sources in screen space (the exit tally's flying
// records) are pixels of the 320-pixel screen; the others are world pixels, so the camera's left
// edge is taken off and the view is the simulation's own (wider in the widescreen simulation).

AudioEvent audio_event(const AudioCommand& c, LogicalTime at, const GameState& st) {
    AudioEvent e;
    e.at = at;
    e.command = c;
    if (c.kind != AudioCommandKind::SoundEffect || c.source.kind == AudioSourceKind::None) return e;
    const auto left = c.source.screen_space ? 0 : camera_px_x(st);
    const auto width = c.source.screen_space ? kViewWidth : std::max<int>(st.view.geo.width_px, kViewWidth);
    e.pan = def::screen_pan(c.source.origin.x, left, width);
    e.positioned = true;
    return e;
}

// Moves `sched` over every clock event at or before `target`: all events of one instant in tie
// order (`on_event`), then the play flow (`run`, which returns false to stop at that instant).
template <class OnEvent, class Run>
void run_clocks(Scheduler& sched, LogicalTime target, OnEvent on_event, Run run) {
    for (;;) {
        LogicalTime at{};
        Scheduler::Event e = sched.peek(target, at);
        if (e == Scheduler::Event::None) return;
        const LogicalTime instant = at;
        while (e != Scheduler::Event::None) {
            sched.consume(e);
            on_event(e, instant);
            e = sched.peek(instant, at);
        }
        if (!run()) return;
    }
}

}  // namespace

Game::Game(const assets::AssetStore& store, const GameConfig& config) : Game(store, config, Options{}) {}

Game::Game(const assets::AssetStore& store, const GameConfig& config, Options options)
    : store_(store),
      cfg_(config),
      options_(std::move(options)),
      st_(std::make_unique<GameState>()),
      engine_(engine_assets(store)) {
    if (options_.check_slot_identities) slot_identity_check_ = std::make_unique<SlotIdentityCheck>();
    // Every level decoded up front: the original's loads become zero-time lookups.
    levels_.reserve(kLevelCount);
    for (unsigned i = 0; i < kLevelCount; ++i) levels_.push_back(store_.load_level(static_cast<int>(i)));
    sim_assets_.game = &store_.assets();
    for (unsigned i = 0; i < kLevelCount; ++i) sim_assets_.levels[i] = &levels_[i];
    if (options_.direct_start) arm_direct_start(*st_, options_.direct_start->level, options_.direct_start->expert);
    if (!request_wide_simulation(options_.wide_simulation_width))
        unreachable_quirk("Game: widescreen simulation width outside 320..640 in steps of 16");
    request_modern_camera(options_.modern_camera);
    request_responsive_controls(options_.responsive_controls);
    run_machine();
}

bool Game::request_wide_simulation(u16 width) {
    if (!valid_wide_width(width)) return false;
    st_->view.requested_width = width;
    return true;
}

Game::~Game() = default;

Sim Game::sim() {
    Sim result{*st_, sim_assets_, cfg_, out_, slot_identity_check_.get()};
    if (options_.rule_observer) {
        result.observer_context = this;
        result.observe_rule = [](void* context, const RuleObservation& event, const GameState& state) {
            static_cast<Game*>(context)->options_.rule_observer(event, state);
        };
    }
    return result;
}

void Game::notify(void* context, const FlowEvent& event) {
    Game& game = *static_cast<Game*>(context);
    if (!game.options_.observer) return;
    // The commands issued so far reach the audio observer before the observation point (same
    // logical instant: the engine sees no difference).
    game.drain_audio();
    game.options_.observer(event, game);
}

// Runs the play flow while the wait in force is over: each step runs to its next wait, its audio
// commands are applied at the current instant, and its pace becomes the wait in force.
void Game::run_machine() {
    const FlowHooks hooks{&Game::notify, this};
    while (sched_.wait_over(frame_wait_over(*st_))) {
        Sim g = sim();
        const Pace pace = step_program(g, hooks);
        drain_audio();
        collect_scene();
        if (pace == Pace::Done) unreachable_quirk("the program returned (step_program Pace::Done)");
        sched_.begin_wait(pace);
    }
}

void Game::collect_scene() {
    if (out_.scene_serial == scene_seen_) return;
    scene_seen_ = out_.scene_serial;
    if (!options_.collect_scenes) return;
    // How the palette got here: a fade when no instantaneous write happened since the last
    // collection (the simulation raises palette_cut for those).
    const PaletteChange moved = out_.palette_cut ? PaletteChange::Cut : PaletteChange::Fade;
    out_.palette_cut = false;
    // The fade in progress completed with the time of the retrace its first change comes with.
    std::shared_ptr<const PaletteAhead> ahead;
    if (out_.palette_ahead) {
        auto a = std::make_shared<PaletteAhead>(*out_.palette_ahead);
        a->first_at = sched_.next_retrace;
        ahead = std::move(a);
    }
    out_.palette_ahead.reset();
    if (!scenes_out_.empty() && scenes_out_.back().at == sched_.now) {
        // Several publications of one instant give one entry. Its palette_change must still say
        // how its palette was reached from the previous entry's: a fade only when each part of
        // the chain was one (a palette load followed by a fade step in the same instant is a cut).
        Scene& back = scenes_out_.back().scene;
        PaletteChange change = moved;
        if (out_.scene.palette == back.palette) change = back.palette_change;
        else if (back.palette != prior_palette_ && (back.palette_change != PaletteChange::Fade || moved != PaletteChange::Fade)) change = PaletteChange::Cut;
        back = out_.scene;
        back.palette_change = change;
        back.palette_ahead = ahead;
    } else {
        prior_palette_ = newest_palette_;
        scenes_out_.push_back(ScenePublication{sched_.now, out_.scene});
        scenes_out_.back().scene.palette_change = moved;
        scenes_out_.back().scene.palette_ahead = ahead;
    }
    newest_palette_ = out_.scene.palette;
}

void Game::drain_audio() {
    for (const AudioCommand& c : out_.audio) {
        if (options_.audio_observer) options_.audio_observer(c);
        if (options_.collect_audio_events) audio_events_.push_back(audio_event(c, sched_.now, *st_));
        const audio::CommandResult r = engine_.apply(engine_command(c));
        if (c.kind != AudioCommandKind::OutputStart) continue;
        if (r.block) audio_out_.push_back(AudioBlock{sched_.now, *r.block});
        if (engine_.block_chain_armed()) {
            sched_.start_audio_clock();
        } else {
            sched_.audio_running = false;
        }
    }
    out_.audio.clear();
}

void Game::on_clock_event(Scheduler::Event event, LogicalTime at) {
    switch (event) {
    case Scheduler::Event::TimerTick: {
        Sim g = sim();
        timer_tick(g);
        break;
    }
    case Scheduler::Event::Retrace:
        break;   // counted by the scheduler
    case Scheduler::Event::AudioBlock:
        if (std::optional<audio::PcmBlock> b = engine_.mix_block()) audio_out_.push_back(AudioBlock{at, *b});
        if (!engine_.block_chain_armed()) sched_.audio_running = false;
        break;
    case Scheduler::Event::None:
        break;
    }
}

void Game::advance(LogicalDuration dt) {
    const LogicalTime target = sched_.now + dt;
    run_clocks(
        sched_, target, [this](Scheduler::Event e, LogicalTime at) { on_clock_event(e, at); },
        [this] {
            run_machine();
            return true;
        });
    sched_.now = target;
}

bool Game::look_ahead(LogicalDuration limit, LookAhead& ahead, const std::function<bool(const Scene&)>& on_screen) const {
    // The exact low-latency mode needs the next cel even when a new key changes the next step.
    if (!ahead.st_) ahead.st_ = std::make_unique<GameState>();
    GameState& st = *ahead.st_;
    StepOutput& out = ahead.out_;
    Scheduler& sched = ahead.sched_;
    st = *st_;
    out.audio.clear();
    out.scene = out_.scene;
    out.scene_serial = out_.scene_serial;
    out.palette_cut = out_.palette_cut;
    out.palette_ahead.reset();
    sched = sched_;
    Sim g{st, sim_assets_, cfg_, out};
    u64 seen = out.scene_serial;
    bool published = false;
    try {
        run_clocks(
            sched, sched.now + limit,
            [&g](Scheduler::Event e, LogicalTime) {
                if (e == Scheduler::Event::TimerTick) timer_tick(g);
            },
            [&] {
                while (sched.wait_over(frame_wait_over(st))) sched.begin_wait(step_program(g, FlowHooks{}));
                out.audio.clear();
                published = out.scene_serial != seen && !(on_screen && on_screen(out.scene));
                seen = out.scene_serial;
                return !published;
            });
    } catch (const UnreachableQuirk&) {
        return false;
    }
    if (published) out.scene.palette_change = out.palette_cut ? PaletteChange::Cut : PaletteChange::Fade;
    return published;
}

void Game::key_event(Key key, bool down) {
    const u8 code = static_cast<u8>(key_index(key) | (down ? 0x00u : 0x80u));
    Sim g = sim();
    if (keyboard_byte(g, code).quit) quit_requested_ = true;
    drain_audio();
    sched_.note_key_event();
    run_machine();
}

void Game::discard_input(std::span<const u8> held_sources) {
    auto& input = st_->input;
    // A window cut is not a keyboard interrupt. Even a break code ends a demo.
    if (held_sources.empty()) {
        if (input.source == InputSource::Keyboard) input = {};
        else input.key_down_table.fill(0);
    } else {
        std::ranges::transform(held_sources, input.key_down_table.begin(),
                               [](u8 sources) -> u8 { return sources ? 0xFF : 0; });
    }
    input.last_scan_code = 0;
    auto& controls = st_->controls;
    controls.pressed.clear();
    controls.looking = false;
    controls.jump_frames = controls.jump_wait = controls.fire_wait = controls.fire_aim = 0;
}

void Game::debug_keyboard_byte(u8 code) {
    Sim g = sim();
    if (keyboard_byte(g, code).quit) quit_requested_ = true;
}

std::vector<ScenePublication> Game::take_scenes() {
    std::vector<ScenePublication> scenes;
    scenes.swap(scenes_out_);
    return scenes;
}

std::vector<AudioEvent> Game::take_audio_events() {
    std::vector<AudioEvent> events;
    events.swap(audio_events_);
    return events;
}

std::vector<AudioBlock> Game::take_audio() {
    std::vector<AudioBlock> blocks;
    blocks.swap(audio_out_);
    return blocks;
}

}  // namespace pre2
