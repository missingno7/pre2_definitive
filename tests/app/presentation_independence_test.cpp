#include <SDL3/SDL.h>
#include <definitive/key_names.hpp>
#include <definitive/step_trace.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <vector>

#include "app/host.hpp"
#include "platform/platform.hpp"
#include "render/pack.hpp"
#include "shell/app_loop.hpp"
#include "../../tools/headless/ds_image.hpp"
#include "../../tools/headless/scenario.hpp"

namespace {

using namespace pre2;
using namespace pre2::app;

struct Variant {
    const char* name;
    unsigned draws;
    bool smooth = false;
    bool wide = false;
    bool packed = false;
    bool sound = false;
    bool hud = true;
    bool shell_loop = false;
    bool slow_draw = false;
};

using Sound = std::tuple<AudioCommandKind, u16, AudioSourceKind, bool, u8, DefSoundOriginKind,
                         u32, u64, u64, u64, double, double>;

Sound sound(const AudioCommand& command) {
    const auto& s = command.source;
    const auto& o = s.origin;
    return {command.kind, command.id, s.kind, s.screen_space, s.slot, o.kind,
            o.slot, o.generation, o.epoch, o.definition, o.x, o.y};
}

struct Step {
    FlowEventKind kind;
    LogicalTime at;
    u64 digest;
    std::size_t sound_count;
    bool operator==(const Step&) const = default;
};

struct Trace {
    std::vector<Step> steps;
    std::vector<Sound> sounds;
};

u64 digest(const Game& game, const headless::TraceHistory& history) {
    const auto& s = game.state();
    const auto levels = game.levels();
    const auto level = s.level.loaded_level;
    headless::DsImage image;
    headless::build_ds_image(s, level < levels.size() ? &levels[level] : nullptr, history, image);
    def::Digest d;
    for (u8 byte : image.b) d.add(byte);
    for (u8 tile : s.level.map) d.add(tile);
    for (u8 key : s.input.key_down_table) d.add(key);
    for (const auto& entry : s.input_log.entries) {
        d.add(entry.value);
        d.add(entry.count);
    }
    for (auto count : s.view.pool_count) d.add(count);
    for (auto count : s.view.pool_highwater) d.add(count);
    d.add(s.clocks.timer_tick_count);
    d.add(game.scheduler().retrace_count);
    d.add(game.scheduler().turn_serial);
    d.add(s.present.sim_step);
    d.add(s.present.sim_frame);
    d.add(s.active_surface);
    d.add(s.view.requested_width);
    d.add(s.view.latched_width);
    d.add(game.view_width());
    d.add(s.flow.program);
    d.add(s.flow.frame);
    d.add(s.flow.nested);
    d.add(s.game.score);
    return d.value();
}

void require(bool ok, const char* problem) {
    if (!ok) throw std::runtime_error(problem);
}

void key_event(unsigned pc, bool down) {
    const auto* key = def::keyboard::by_pc(pc);
    require(key != nullptr, "recording key has no physical SDL key");
    SDL_Event e{};
    e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    e.key.scancode = static_cast<SDL_Scancode>(key->usage);
    e.key.down = down;
    require(SDL_PushEvent(&e), "SDL key event rejected");
}

void finger_event(bool down, const TouchCircle& button, int w, int h) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_FINGER_DOWN : SDL_EVENT_FINGER_UP;
    e.tfinger.touchID = 42;
    e.tfinger.fingerID = 1;
    e.tfinger.x = button.x / static_cast<float>(w);
    e.tfinger.y = button.y / static_cast<float>(h);
    require(SDL_PushEvent(&e), "SDL finger event rejected");
}

void load_pack(GameSession& session, unsigned level) {
    const auto catalog = session.pack_catalog();
    const auto key = render::level_backdrop_key(level);
    const auto* original = catalog.find(key);
    require(original != nullptr, "pack backdrop declaration missing");
    def::PackLayer layer;
    auto& replacement = layer.replacements[key] = *original;
    replacement.frames = {std::make_shared<def::Image>(2 * replacement.width, 2 * replacement.height,
        std::vector<def::Color>(4 * replacement.width * replacement.height, {80, 120, 160}))};
    session.use_pack({std::move(layer)});
}

Trace run(const char* data, const headless::Scenario& scenario, const Variant& mode) {
    platform::PlatformConfig cfg;
    cfg.audio = mode.sound;
    cfg.video_driver = cfg.audio_driver = "dummy";
    cfg.vsync = false;
    platform::Platform platform(cfg);
    SDL_VirtualJoystickDesc pad;
    SDL_INIT_INTERFACE(&pad);
    pad.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    pad.naxes = SDL_GAMEPAD_AXIS_COUNT;
    pad.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    pad.name = "Independence test pad";
    const auto id = SDL_AttachVirtualJoystick(&pad);
    require(id != 0, "could not attach virtual pad");

    Trace trace;
    headless::TraceHistory history;
    SessionOptions options;
    options.direct_start = Game::DirectStart{static_cast<u8>(scenario.level), scenario.expert != 0};
    options.audio_observer = [&](const AudioCommand& command) { trace.sounds.push_back(sound(command)); };
    options.rule_observer = [&](const RuleObservation& event, const GameState& state) {
        history.observe(event, state);
    };
    options.observer = [&](const FlowEvent& e, const Game& game) {
        if (e.kind == FlowEventKind::TickEnd || e.kind == FlowEventKind::NestedFrameEnd)
            trace.steps.push_back({e.kind, game.now(), digest(game, history), trace.sounds.size()});
    };
    auto session = std::make_unique<GameSession>(data, program_config(), options);
    auto& audio = platform.audio();
    if (mode.sound) require(audio.available() && audio.pause(true), "could not stall the dummy audio device");
    session->open_audio(mode.sound ? static_cast<u32>(audio.sample_rate()) : 0, audio.channels());
    auto settings = configuration({}, default_settings(false));
    settings.active().mode = mode.wide ? app::Mode::Widescreen : app::Mode::Enhanced;
    settings.active().simulation = Simulation::Classic;
    settings.active().interpolate = mode.smooth;
    settings.active().smooth_fades = mode.smooth;
    settings.active().smooth_transitions = mode.smooth;
    settings.active().run_ahead = mode.smooth;
    settings.active().hd_tiles = mode.packed;
    settings.active().hud = mode.hud ? render::HudLayout::Anchored : render::HudLayout::None;
    HostOptions host_options;
    settings.active().touch = def::sdl::TouchControls::on;
    host_options.direct_start = true;
    auto host = std::make_unique<Host>(*session, settings, host_options);
    int w{}, h{};
    platform.window_size(w, h);
    host->set_window(w, h);
    if (mode.packed) load_pack(*session, static_cast<unsigned>(scenario.level));

    shell::LoopHooks hooks;
    hooks.menu = [&](const SDL_Event& e, std::optional<def::PointerSample> p, platform::PadLabels) {
        return host->menu_event(e, p);
    };
    hooks.key = [&](const KeyEvent& k) { host->key(k.key, k.down); };
    hooks.pointer = [&](platform::PointerEvent p) {
        p.x *= static_cast<float>(w);
        p.y *= static_cast<float>(h);
        host->pointer(p);
    };
    hooks.pad = [&](const platform::PadEvent& e) { host->pad(pad_input(e.control), e.down, PadStyle::Xbox, e.pad); };
    platform::InputEvents events;
    const auto poll = [&] {
        platform.poll(events, hooks.menu);
        for (const auto& k : events.keys) hooks.key(k);
        for (const auto& p : events.pointers) hooks.pointer(p);
        for (const auto& e : events.pads) hooks.pad(e);
    };
    poll();
    auto* controller = SDL_GetGamepadFromID(id);
    require(controller != nullptr, "platform did not open the virtual pad");
    auto* joystick = SDL_GetGamepadJoystick(controller);

    const Game& game = session->game();
    for (int i = 0; i < 200 && game.state().present.sim_frame < 2; ++i) {
        key_event(key_index(Key::Space), (i % 8) < 4);
        poll();
        host->advance(LogicalDuration::from_ns(40'000'000));
    }
    key_event(key_index(Key::Space), false);
    poll();
    require(game.state().present.sim_frame >= 2, "recording never reached gameplay");
    require(game.view_width() == 320, "visual widescreen changed the rules view");

    std::array<u8, kKeyCount> held{};
    std::vector<std::byte> state_before(sizeof(GameState));
    std::vector<float> pcm;
    std::array<std::byte, sizeof(Scheduler)> clock_before;
    bool pack_seen = false, wide_seen = false, key_seen = false, touch_seen = false, pad_seen = false;
    std::size_t stalled_frames = 0;
    const auto bash = host->touch_controls().layout().button(TouchButton::Bash);
    constexpr auto tick = render::kPresentationDelay;
    int n = 0;
    unsigned part = 0;
    std::size_t requests = 0;
    unsigned draw_calls = 0;
    unsigned delayed_draws = 0;
    const auto queue_input = [&] {
        const auto next = headless::scenario_keys(scenario, 0, n);
        for (unsigned key = 1; key < held.size(); ++key)
            if (next[key] != held[key]) key_event(key, next[key] != 0);
        held = next;
        if (n == 33 || n == 34) finger_event(n == 33, bash, w, h);
        if (n == 35 || n == 36)
            require(SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_DPAD_LEFT, n == 35),
                    "SDL pad event rejected");
    };
    const auto draws = [&] { return mode.draws == 8 ? static_cast<unsigned>((n * 17 + 3) % 8) : mode.draws; };
    const auto check_output = [&] {
        require(std::memcmp(&game.state(), state_before.data(), state_before.size()) == 0,
                "drawing or audio output wrote GameState");
        require(std::memcmp(&game.scheduler(), clock_before.data(), clock_before.size()) == 0 &&
                trace.sounds.size() == requests, "drawing or audio output advanced the game or requested sound");
    };
    hooks.fixed_step = [&] { return LogicalDuration::from_units(tick.frac * (part + 1) / 7 - tick.frac * part / 7); };
    hooks.advance = [&](LogicalDuration dt) {
        host->advance(dt);
        if (part == 2) {
            if (n == 0) key_seen = game.state().input.key_down_table[key_index(Key::Right)] != 0;
            if (n == 33) touch_seen = game.state().input.key_down_table[key_index(Key::Space)] != 0;
            if (n == 35) pad_seen = game.state().input.key_down_table[key_index(Key::Left)] != 0;
        }
        if (part < draws() || (mode.sound && part == 6)) {
            std::memcpy(state_before.data(), &game.state(), state_before.size());
            std::memcpy(clock_before.data(), &game.scheduler(), clock_before.size());
            requests = trace.sounds.size();
        }
    };
    hooks.frame = [&] {
        const auto frame = host->frame();
        if (mode.slow_draw && part == 0 && (n == 0 || n == 33 || n == 35)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            ++delayed_draws;
        }
        ++draw_calls;
        pack_seen |= frame.density > 1;
        wide_seen |= frame.width / frame.density > 320;
        return platform::VideoFrame{frame.width, frame.height, frame.xrgb, frame.pixel_aspect, frame.density, frame.serial};
    };
    if (mode.hud) hooks.ui = [&] { return host->ui(); };
    if (mode.sound) hooks.fill_audio = [&](platform::AudioOutput& out) {
        if (part != 6) return;
        const auto queued = out.queued_frames();
        bool clear = false;
        session->pump_audio(queued, pcm, clear);
        if (clear) require(out.clear(), "stalled device did not clear");
        if (!pcm.empty()) require(out.queue(pcm), "stalled device rejected PCM");
        if (queued > stalled_frames) stalled_frames = queued;
    };
    if (mode.shell_loop) {
        hooks.done = [&] {
            check_output();
            if (++part == 7) {
                part = 0;
                ++n;
            }
            if (part == 2) queue_input();
            return n == scenario.max_ticks;
        };
        const auto loop = shell::run(platform, hooks, 0);
        require(loop.frames == 7u * static_cast<unsigned>(scenario.max_ticks) &&
                platform.frames_presented() == loop.frames, "shell loop missed SDL presents");
    } else {
        for (; n < scenario.max_ticks; ++n) {
            for (part = 0; part < 7; ++part) {
                if (part == 2) {
                    queue_input();
                    poll();
                }
                hooks.advance(hooks.fixed_step());
                if (part < draws()) {
                    hooks.frame();
                    if (hooks.ui) hooks.ui();
                }
                if (hooks.fill_audio) hooks.fill_audio(audio);
                if (part < draws() || (mode.sound && part == 6)) check_output();
            }
        }
    }
    require(SDL_DetachVirtualJoystick(id), "could not detach virtual pad");
    require(key_seen && touch_seen && pad_seen, "raw key, touch or pad events did not reach gameplay");
    require(!mode.smooth || (session->stats().renders == draw_calls && session->stats().looks_ahead > 0),
            "fractional draws did not exercise rendering and look-ahead");
    require(!mode.packed || pack_seen, "generated pack did not reach the picture");
    require(!mode.wide || wide_seen, "wide picture did not reach the presenter");
    require(!mode.sound || stalled_frames > 0, "stalled audio device had no queued PCM");
    require(!mode.slow_draw || delayed_draws == 3, "slow drawing was not exercised");
    return trace;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        const auto scenario = headless::load_scenario(argv[2]);
        const auto base = run(argv[1], scenario, {"no drawing", 0});
        require(base.steps.size() > 400 && base.sounds.size() > 10, "recording did not exercise gameplay and sound");
        for (const Variant mode : {Variant{"one", 1}, Variant{"three", 3, true},
                                   Variant{.name = "seven through shell", .draws = 7, .smooth = true,
                                           .sound = true, .shell_loop = true},
                                   Variant{"irregular fractional", 8, true},
                                   Variant{.name = "slow and skipped", .draws = 8, .smooth = true, .slow_draw = true},
                                   Variant{"visual widescreen", 1, false, true},
                                   Variant{"generated pack", 1, false, false, true},
                                   Variant{"stalled audio", 1, false, false, false, true},
                                   Variant{"HUD hidden", 1, false, false, false, false, false},
                                   Variant{"wide, packed, HUD hidden, stalled audio", 3, true, true, true, true, false}}) {
            const auto next = run(argv[1], scenario, mode);
            require(base.steps.size() == next.steps.size(), "logical step count changed");
            require(base.sounds.size() == next.sounds.size(), "sound request count changed");
            std::size_t compared_sounds = 0;
            for (std::size_t i = 0; i < base.steps.size(); ++i) {
                if (!(base.steps[i] == next.steps[i])) {
                    std::fprintf(stderr, "%s: state or sound count differed at step %zu\n", mode.name, i);
                    return 1;
                }
                while (compared_sounds < base.steps[i].sound_count) {
                    require(base.sounds[compared_sounds] == next.sounds[compared_sounds], "ordered sound requests changed");
                    ++compared_sounds;
                }
            }
            require(base.sounds == next.sounds, "trailing sound requests changed");
            std::printf("%s: %zu logical steps, %zu sound requests\n", mode.name, next.steps.size(), next.sounds.size());
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
