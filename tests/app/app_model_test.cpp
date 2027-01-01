// App-layer models that need no game files: the settings record and its JSON file (round trip,
// precedence, unknown keys, invalid values, limits, atomic replacement), the display layout, the
// overlay model (navigation, a row edit saves only its field), the touch math (stick
// thresholds, up only with BASH, edge-driven taps), the progress record and its file, and the
// level select (unlocking, navigation, taps, layout).
//
// Usage: pre2-app-model-test <scratch folder>. Exit 0 = pass.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "app/controls.hpp"
#include "app/display_layout.hpp"
#include "app/level_select.hpp"
#include "app/overlay.hpp"
#include "app/progress.hpp"
#include "app/settings.hpp"
#include "app/touch_controls.hpp"
#include "app/touch_editor.hpp"
#include <definitive/ui_canvas.hpp>
#include "game/tables/frontend.hpp"

namespace {

using namespace pre2;
using namespace pre2::app;

int failures = 0;
void check(bool ok, const char* what) {
    if (!ok && ++failures <= 50) std::printf("FAIL %s\n", what);
}

std::string read_file(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
void write_file(const std::filesystem::path& p, const std::string& s) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f << s;
}

void settings_values() {
    Settings s;
    check(set_setting(s, SettingId::Mode, "widescreen") && s.mode == Mode::Widescreen, "mode by name");
    check(!set_setting(s, SettingId::Mode, "wide") && s.mode == Mode::Widescreen, "bad mode leaves field");
    check(set_setting(s, SettingId::Mute, "on") && s.mute, "bool on");
    check(set_setting(s, SettingId::Mute, "0") && !s.mute, "bool 0");
    check(!set_setting(s, SettingId::WindowScale, "7") && !set_setting(s, SettingId::WindowScale, "2.5"), "window_scale range/integer");
    check(set_setting(s, SettingId::Hud, "none") && s.hud == render::HudLayout::None, "hud none");
    check(set_setting(s, button_setting(Action::Look, 1), "left_trigger") && bound_button(s, Action::Look, 1) == PadSlot::LeftTrigger, "a button by name");
    check(set_setting(s, key_setting(Action::Jump, 0), "w") && bound_key(s, Action::Jump, 0) == Key::W, "a key by name");
    check(!set_setting(s, key_setting(Action::Jump, 0), "f10") && !set_setting(s, key_setting(Action::Jump, 0), "esc") && bound_key(s, Action::Jump, 0) == Key::W,
          "the keys of the menus are not to be had");
    SettingId id{};
    check(find_setting("frame-cap", id) && id == SettingId::FrameCap, "option name");
    // The audio settings: defaults, names, ranges and the overlay rows.
    {
        const Settings d;
        check(d.audio == AudioMode::Enhanced && d.music_volume == 100 && d.effects_volume == 100 && d.spatial_effects, "audio defaults");
        Settings a;
        check(set_setting(a, SettingId::Audio, "original") && a.audio == AudioMode::Original, "audio original");
        check(!set_setting(a, SettingId::Audio, "stereo") && a.audio == AudioMode::Original, "bad audio mode");
        check(find_setting("music-volume", id) && id == SettingId::MusicVolume, "music-volume option");
        check(find_setting("effects-volume", id) && id == SettingId::EffectsVolume, "effects-volume option");
        check(find_setting("spatial-effects", id) && id == SettingId::SpatialEffects, "spatial-effects option");
        check(set_setting(a, SettingId::MusicVolume, "40") && a.music_volume == 40 && !set_setting(a, SettingId::MusicVolume, "101"), "music range");
        check(set_setting(a, SettingId::EffectsVolume, "0") && a.effects_volume == 0 && !set_setting(a, SettingId::EffectsVolume, "-1"), "effects range");
        adjust_setting(a, SettingId::MusicVolume, 1);
        check(a.music_volume == 50, "music steps by ten");
        const auto rows = overlay_rows(OverlayTab::Audio);
        auto has = [&](SettingId want, const char* label) {
            for (const OverlayRow& r : rows)
                if (r.editable() && r.id == want) return std::string(setting_label(want)) == label;
            return false;
        };
        check(has(SettingId::Audio, "Audio") && has(SettingId::MusicVolume, "Music volume") && has(SettingId::EffectsVolume, "Effects volume") &&
                  has(SettingId::SpatialEffects, "Spatial effects"),
              "overlay audio rows");
        OverlayContext ctx;
        Settings e;
        check(row_unavailable(SettingId::MusicVolume, e, ctx).empty() && row_unavailable(SettingId::SpatialEffects, e, ctx).empty(), "rows available in enhanced");
        e.audio = AudioMode::Original;
        check(row_unavailable(SettingId::MusicVolume, e, ctx) == "enhanced only" && row_unavailable(SettingId::EffectsVolume, e, ctx) == "enhanced only" &&
                  row_unavailable(SettingId::SpatialEffects, e, ctx) == "enhanced only" && row_unavailable(SettingId::Audio, e, ctx).empty(),
              "rows unavailable in original");
        ctx.audio_available = false;
        check(row_unavailable(SettingId::Audio, e, ctx) == "no audio device", "audio unavailable without a device");
    }
    // Every setting cycles back to itself and survives text.
    for (std::size_t i = 0; i < kSettingCount; ++i) {
        const auto sid = static_cast<SettingId>(i);
        Settings a;
        Settings b = a;
        set_setting(b, sid, setting_text(a, sid));
        check(a == b, "text round trip");
        adjust_setting(b, sid, 1);
        adjust_setting(b, sid, -1);
        check(same_setting(a, b, sid), "adjust +1 -1");
    }
}

void settings_json(const std::filesystem::path& dir) {
    const Settings defaults = default_settings(false);
    std::vector<std::string> warnings;
    // Round trip with every field changed, and unknown members (compound too) kept verbatim.
    SettingsDocument doc;
    doc.values = defaults;
    doc.values.mode = Mode::Enhanced;
    doc.values.frame_cap = 60;
    doc.values.volume = 40;
    const std::string with_unknown = R"({"future": {"a": [1, 2, {"b": null}]}, "mode": "enhanced", "frame_cap": 60,
        "volume": 40, "button_look": "west", "note": "caf\u00e9"})";
    check(parse_settings(with_unknown, defaults, doc, warnings), "parse with unknown");
    check(doc.unknown.size() == 2 && doc.unknown[0].raw_value == R"({"a": [1, 2, {"b": null}]})" && doc.unknown[1].key == "note",
          "unknown members kept");
    SettingsDocument again;
    check(parse_settings(serialize_settings(doc), defaults, again, warnings), "reparse");
    check(again.values == doc.values && again.unknown.size() == 2 && again.unknown[0].raw_value == doc.unknown[0].raw_value &&
              again.unknown[1].raw_value == "\"caf\\u00e9\"",
          "round trip");
    check(defaults.frame_scale == def::FrameScale::fit, "fit by default");
    check(parse_settings(R"({"integer_scaling":true})", defaults, doc, warnings) &&
              doc.values.frame_scale == def::FrameScale::integer && doc.unknown.empty(), "legacy integer");
    const auto migrated = serialize_settings(doc);
    check(migrated.find("integer_scaling") == std::string::npos &&
              parse_settings(migrated, defaults, again, warnings) && again.values == doc.values, "save migrated scale");
    check(parse_settings(R"({"integer_scaling":false})", defaults, doc, warnings) &&
              doc.values.frame_scale == def::FrameScale::fit, "legacy fit");
    check(parse_settings(R"({"scaling":"stretch"})", defaults, doc, warnings) &&
              doc.values.frame_scale == def::FrameScale::stretch &&
              parse_settings(serialize_settings(doc), defaults, again, warnings) && again.values == doc.values, "stretch round trip");
    // Invalid known values fall back per key; siblings survive.
    warnings.clear();
    check(parse_settings(R"({"mode": "bogus", "mute": "yes", "volume": 30, "window_scale": 2.5, "fullscreen": true})", defaults, doc, warnings),
          "parse invalid values");
    check(doc.values.mode == defaults.mode && doc.values.mute == defaults.mute && doc.values.window_scale == defaults.window_scale &&
              doc.values.volume == 30 && doc.values.fullscreen,
          "fallback per key");
    check(warnings.size() == 3, "a warning per invalid key");
    // Malformed: defaults, file kept.
    check(!parse_settings(R"({"mode": "enhanced",})", defaults, doc, warnings) && doc.keep_file && doc.values == defaults, "trailing comma");
    check(!parse_settings(R"({"mode": "enhanced"} x)", defaults, doc, warnings) && doc.keep_file, "junk after");
    check(!parse_settings(R"({"x": [1, 2)", defaults, doc, warnings) && doc.keep_file, "unterminated unknown");
    // Limits: depth 32 (the top object counts), 64 KiB.
    std::string deep = "{\"x\": ";
    for (int i = 0; i < 31; ++i) deep += "[";
    for (int i = 0; i < 31; ++i) deep += "]";
    check(parse_settings(deep + "}", defaults, doc, warnings), "depth 32 accepted");
    check(!parse_settings("{\"x\": [" + deep.substr(6) + "]}", defaults, doc, warnings), "depth 33 rejected");
    std::string big = "{\"pad\": \"" + std::string(kSettingsMaxBytes, 'a') + "\"}";
    check(!parse_settings(big, defaults, doc, warnings) && doc.keep_file, "64 KiB limit");
    // A newer version: values read, file kept.
    check(parse_settings(R"({"version": 3, "mute": true})", defaults, doc, warnings) && doc.keep_file && doc.values.mute, "newer version");

    // The store: defaults < file < command line; commit saves only the edited field; unknown
    // keys survive a save; the save replaces the old file.
    const std::filesystem::path path = dir / "settings.json";
    // Upgrade a v2 profile, including secondary controls and the edited layout.
    write_file(path, R"({"version":2,"integer_scaling":true,"filter":"linear","key_jump_2":"x",
        "button_jump_2":"west","touch_jump":"bottom_right 210 230 130","touch_opacity":80})");
    SettingsStore upgrade(path, defaults);
    upgrade.load();
    const auto old = upgrade.active();
    check(old.frame_scale == def::FrameScale::integer && old.filter == Filter::Linear &&
              old.touch_opacity == 80, "public display and touch settings");
    upgrade.active().mute = true;
    check(upgrade.commit(SettingId::Mute), "save upgraded profile");
    SettingsDocument upgraded;
    check(load_settings(path, defaults, upgraded, warnings) == LoadResult::loaded &&
              upgraded.unknown.empty() && upgraded.values.mute, "read upgraded profile");
    upgraded.values.mute = old.mute;
    const auto profile = serialize_settings(upgraded);
    check(upgraded.values == old && profile.find("bottom_right 210 230 130") != std::string::npos &&
              profile.find("key_jump_2") != std::string::npos && profile.find("button_jump_2") != std::string::npos,
          "bindings and layout survive a settings edit");
    std::filesystem::remove(path);
    write_file(path, R"({"version": 1, "mode": "enhanced", "volume": 70, "zzz_later": [true]})");
    SettingsStore store(path, defaults);
    store.load();
    check(store.active().mode == Mode::Enhanced && store.active().volume == 70 && store.active().vsync, "file over defaults");
    std::string error;
    check(store.override_setting("volume", "20", error) && store.active().volume == 20, "cli over file");
    check(!store.override_setting("volume", "200", error) && !store.override_setting("nope", "1", error), "cli rejects");
    store.active().mute = true;
    check(store.commit(SettingId::Mute), "commit");
    SettingsDocument saved;
    check(load_settings(path, defaults, saved, warnings) == LoadResult::loaded, "reload");
    check(saved.values.mute && saved.values.volume == 70 && saved.values.mode == Mode::Enhanced, "only the edited field saved");
    check(saved.unknown.size() == 1 && saved.unknown[0].raw_value == "[true]", "unknown key written back");
    store.active().filter = Filter::Linear;
    check(store.commit(SettingId::Filter), "second commit replaces the file");
    check(load_settings(path, defaults, saved, warnings) == LoadResult::loaded && saved.values.filter == Filter::Linear && saved.values.mute,
          "replaced");
    check(!std::filesystem::exists(dir / "settings.json.tmp"), "no temporary left");
    // A broken file is never overwritten.
    write_file(path, "{broken");
    SettingsStore broken(path, defaults);
    broken.load();
    broken.active().mute = true;
    check(!broken.commit(SettingId::Mute) && read_file(path) == "{broken" && !broken.save_problem().empty(), "broken file kept");
    // Missing file: defaults, created on the first commit.
    std::filesystem::remove(path);
    SettingsStore fresh(path, defaults);
    fresh.load();
    check(fresh.active() == defaults && fresh.save_problem().empty(), "missing = defaults");
    fresh.active().volume = 50;
    check(fresh.commit(SettingId::Volume) && std::filesystem::exists(path), "created");
}

// Version 1 of the file held every setting: only what differs from its defaults is the player's.
void settings_version_1(const std::filesystem::path& dir) {
    const Settings defaults = default_settings(false);
    SettingsDocument doc;
    std::vector<std::string> warnings;
    const std::string old = R"({"version": 1, "mode": "enhanced", "backdrop": "black", "pixel_aspect": "crt", "run_ahead": false,
        "responsive_controls": false, "volume": 100, "hud": "left", "pad_south": "jump", "pad_east": "fire", "pad_west": "fire",
        "pad_north": "look", "pad_back": "escape", "pad_start": "pause", "pad_left_stick": "none", "pad_right_stick": "none",
        "pad_left_shoulder": "enter", "pad_right_shoulder": "look", "pad_left_trigger": "none", "pad_right_trigger": "fire", "later": 1})";
    check(parse_settings(old, defaults, doc, warnings) && warnings.empty(), "a file of 0.1.1");
    Settings want = defaults;
    want.mode = Mode::Enhanced;
    want.hud = render::HudLayout::Left;
    check(doc.values == want, "the player's choices, and today's defaults for the rest");
    const std::string now = serialize_settings(doc);
    check(now.find("\"mode\"") != std::string::npos && now.find("\"later\"") != std::string::npos && now.find("volume") == std::string::npos &&
              now.find("pad_") == std::string::npos && now.find("backdrop") == std::string::npos,
          "written back: only what the player chose");
    // His own buttons are kept: jump on B and the club on A.
    std::string changed = old;
    changed.replace(changed.find("\"pad_south\": \"jump\""), 19, "\"pad_south\": \"fire\"");
    changed.replace(changed.find("\"pad_east\": \"fire\""), 18, "\"pad_east\": \"jump\"");
    check(parse_settings(changed, defaults, doc, warnings), "with other buttons");
    check(button_action(doc.values, PadSlot::South) == Action::Strike && button_action(doc.values, PadSlot::East) == Action::Jump &&
              button_action(doc.values, PadSlot::Start) == Action::Menu,
          "his buttons, and the menu on Start");
    SettingsDocument again;
    check(parse_settings(serialize_settings(doc), defaults, again, warnings) && again.values == doc.values, "and they are stored");
    // A choice equal to the default stays a choice.
    const std::filesystem::path path = dir / "version2.json";
    std::filesystem::remove(path);
    SettingsStore store(path, defaults);
    store.load();
    store.commit(SettingId::Backdrop);
    check(read_file(path).find("\"backdrop\": \"mirror\"") != std::string::npos && read_file(path).find("volume") == std::string::npos, "one setting, one line");
}

void controls_model() {
    const Settings first;
    Settings s;
    const auto play = [&](Key k) { return keyboard_keys(s, k, ControlContext::Play); };
    const auto one = [](Key k) { return GameKeys{k, Key::None}; };
    for (const Key k : {Key::Up, Key::Down, Key::Left, Key::Right, Key::Space, Key::Enter, Key::Pad5, Key::P, Key::F1, Key::F11, Key::Q, Key::Esc})
        check(play(k) == one(k), "at first every key is the original's");
    // A new key: the old one is free, the original's others stay.
    check(bind_key(s, Action::Strike, 0, Key::Ctrl), "bind");
    check(play(Key::Ctrl) == one(Key::Space) && play(Key::Space) == GameKeys{} && play(Key::Enter) == one(Key::Enter) && play(Key::F11) == one(Key::F11), "strike with Ctrl");
    check(keyboard_keys(s, Key::Space, ControlContext::Screens) == one(Key::Space) && keyboard_keys(s, Key::Ctrl, ControlContext::Screens) == one(Key::Space) &&
              keyboard_keys(s, Key::Ctrl, ControlContext::CodeEntry) == one(Key::Ctrl),
          "the game's screens know both, the code screen its own keys");
    // Two actions change keys; the letters of the original give way.
    bind_key(s, Action::Jump, 0, Key::Ctrl);
    check(play(Key::Ctrl) == one(Key::Up) && play(Key::Up) == one(Key::Space), "the two changed places");
    bind_key(s, Action::Left, 1, Key::A);
    check(play(Key::A) == one(Key::Left) && play(Key::Left) == one(Key::Left), "a secondary key beside the primary");
    bind_key(s, Action::StrikeUp, 0, Key::X);
    check(play(Key::X) == GameKeys{Key::Up, Key::Space}, "strike up is two keys");
    bind_key(s, Action::Left, 1, Key::Left);
    check(bound_key(s, Action::Left, 0) == Key::A && bound_key(s, Action::Left, 1) == Key::Left, "primary and secondary change places");
    check(!bind_key(s, Action::Menu, 0, Key::M) && !bind_key(s, Action::Jump, 0, Key::F10) && !bind_key(s, Action::Jump, 0, Key::Esc), "fixed keys");
    bind_key(s, Action::Pause, 0, Key::None);
    check(play(Key::P) == GameKeys{}, "cleared");
    KeyChars chars{};
    chars[key_index(Key::Y)] = 'Z';
    check(key_label(Key::Y, chars) == "Z" && key_label(Key::Y, {}) == "Y" && key_label(Key::Space, chars) == "Space", "the player's own keyboard");
    for (unsigned i = 1; i < kKeyCount; ++i) {
        const Key k = static_cast<Key>(i);
        Key back{};
        if (std::string(key_name(k)) != "none") check(find_key(key_name(k), back) && back == k && key_label(k, {}).size() <= 11, "each key's name, short enough for its field");
    }

    // Buttons. No binding, clearing or exchange may leave the menu without one.
    s = first;
    check(button_action(s, PadSlot::Start) == Action::Menu && !bind_button(s, Action::Menu, 0, PadSlot::Count) && s == first, "the menu's last button cannot be cleared");
    check(!bind_button(s, Action::Pause, 1, PadSlot::Start) && s == first, "nor taken for an empty field");
    check(bind_button(s, Action::Jump, 0, PadSlot::Start) && button_action(s, PadSlot::Start) == Action::Jump && button_action(s, PadSlot::South) == Action::Menu, "but exchanged");
    check(bind_button(s, Action::Menu, 1, PadSlot::LeftStick) && bind_button(s, Action::Menu, 0, PadSlot::Count) && button_action(s, PadSlot::LeftStick) == Action::Menu,
          "or cleared when there is another");
    u32 seed = 1;
    s = first;
    for (int i = 0; i < 20000; ++i) {
        seed = seed * 1103515245u + 12345u;
        const auto a = static_cast<Action>(static_cast<unsigned>(Action::Jump) + (seed >> 16) % kButtonActions);
        bind_button(s, a, (seed >> 20) & 1, static_cast<PadSlot>((seed >> 22) % (kPadSlots + 1)));
        int menu = 0;
        for (std::size_t b = 0; b < kPadSlots; ++b) {
            menu += button_action(s, static_cast<PadSlot>(b)) == Action::Menu;
            int places = 0;
            for (const auto& row : s.buttons) places += static_cast<int>(std::count(row.begin(), row.end(), static_cast<PadSlot>(b)));
            if (places > 1) check(false, "one button, two actions");
        }
        if (menu == 0) check(false, "no menu button left");
    }
    for (auto& b : s.buttons.back()) b = PadSlot::Count;   // as a file may have it
    check(button_action(s, PadSlot::Start) == Action::Menu, "Start opens the menu when nothing does");
}

void display_layout() {
    Settings s;
    s.mode = Mode::Widescreen;
    s.pixel_aspect = PixelAspect::Square;
    s.aspect = Aspect::R16x9;
    check(presentation_width(s, 0, 0) == 356, "16:9 square = 356");
    s.aspect = Aspect::R16x10;
    check(presentation_width(s, 0, 0) == 320, "16:10 square = 320");
    s.aspect = Aspect::R21x9;
    check(presentation_width(s, 0, 0) == 468, "21:9 square = 468");
    s.aspect = Aspect::Window;
    check(presentation_width(s, 20000, 100) == render::kMaxPresentWidth && presentation_width(s, 100, 1000) == 320, "clamped");
    s.pixel_aspect = PixelAspect::Crt;
    check(presentation_width(s, 1600, 1200) == 320, "4:3 crt = 320");
    s.aspect = Aspect::R16x9;
    check(presentation_width(s, 0, 0) == 428, "16:9 crt = 428");
    s.mode = Mode::Enhanced;
    check(presentation_width(s, 0, 0) == 320, "enhanced = 320");
    s.mode = Mode::Faithful;
    s.interpolate = s.smooth_transitions = s.smooth_fades = true;
    const render::PresenterSettings f = presenter_settings(s, 1920, 1080);
    check(!f.interpolation && !f.smooth_transitions && !f.smooth_fades && f.width == 320, "faithful forces everything off");
    s.modern_camera = true;
    s.interpolate = false;
    check(presenter_settings(s, 1920, 1080).interpolation, "the modern camera implies interpolation (faithful)");
    s.mode = Mode::Enhanced;
    check(presenter_settings(s, 1920, 1080).interpolation, "the modern camera implies interpolation (enhanced)");
    s.mode = Mode::Faithful;
    s.modern_camera = false;
    check(std::fabs(frame_pixel_aspect(s, 356, 200) - 5.0 / 6.0) < 1e-12 && frame_pixel_aspect(s, 640, 480) == 1.0, "pixel aspect");
    s.pixel_aspect = PixelAspect::Square;
    check(frame_pixel_aspect(s, 320, 200) == 1.0, "square");
    for (const bool touch : {false, true}) {
        const Settings d = default_settings(touch);
        check(d.run_ahead && d.responsive_controls && d.backdrop == render::BackdropPolicy::Mirror && d.pixel_aspect == PixelAspect::Square,
              "run-ahead, the responsive controls, the mirrored backdrop and square pixels are the defaults");
        check(d.simulation == Simulation::Classic && (d.mode == Mode::Faithful) == !touch, "the original's simulation; its picture on a desktop");
    }
    s = Settings{};
    s.run_ahead = true;
    check(presenter_settings(s, 1920, 1080).run_ahead && !row_unavailable(SettingId::RunAhead, s, {}).empty(), "run-ahead alone has no delay to remove");
    s.modern_camera = true;
    check(row_unavailable(SettingId::RunAhead, s, {}).empty(), "with the modern camera's interpolation it has");
    int w = 0, h = 0;
    window_size_for(Settings{}, w, h);
    check(w == 960 && h == 600, "default window 960x600");
    check(!default_settings(false).modern_camera && !default_settings(true).modern_camera, "the modern camera is off by default, touch included");
}

void overlay_model(const std::filesystem::path& dir) {
    const std::filesystem::path path = dir / "overlay.json";
    std::filesystem::remove(path);
    SettingsStore store(path, default_settings(false));
    store.load();
    std::string error;
    store.override_setting("mode", "widescreen", error);   // run-only
    OverlayContext ctx;
    Overlay o;
    o.open();
    o.layout({0, 0, 480, 300}, store.active(), ctx);
    check(o.tab() == OverlayTab::Display && o.selected() == SettingId::Mode, "opens on the first row");
    o.command(UiCommand::Up, store.active());
    check(o.selected() == SettingId::PixelAspect, "up wraps");
    o.command(UiCommand::NextTab, store.active());
    check(o.tab() == OverlayTab::Window && o.selected() == SettingId::Fullscreen, "next tab");
    o.command(UiCommand::PrevTab, store.active());
    check(o.tab() == OverlayTab::Display && o.selected() == SettingId::Mode, "prev tab");
    o.command(UiCommand::Down, store.active());
    const UiAction a = o.command(UiCommand::Right, store.active());
    check(a.kind == UiAction::Kind::Changed && a.id == SettingId::Aspect && store.active().aspect == Aspect::R16x10, "edit aspect");
    store.commit(a.id);
    SettingsDocument saved;
    std::vector<std::string> warnings;
    load_settings(path, default_settings(false), saved, warnings);
    check(saved.values.aspect == Aspect::R16x10 && saved.values.mode == Mode::Faithful, "row edit saves only its field");
    // Unavailable rows cannot be edited.
    store.active().mode = Mode::Faithful;
    o.layout({0, 0, 480, 300}, store.active(), ctx);
    o.command(UiCommand::Down, store.active());   // interpolation
    check(o.selected() == SettingId::Interpolate && o.command(UiCommand::Activate, store.active()).kind == UiAction::Kind::None,
          "faithful blocks interpolation");
    check(!row_unavailable(SettingId::Interpolate, store.active(), ctx).empty(), "with a reason");
    ctx.audio_available = false;
    check(!row_unavailable(SettingId::Volume, store.active(), ctx).empty(), "no audio reason");
    // The controls: information rows are skipped, a row waits for the new key or button.
    o.command(UiCommand::PrevTab, store.active());
    check(o.tab() == OverlayTab::Gamepad && o.selected_action() == Action::Jump, "prev tab wraps to the gamepad");
    o.command(UiCommand::PrevTab, store.active());
    check(o.tab() == OverlayTab::Keys && o.selected_action() == Action::Left && o.selected_binding() == 0, "the keys, first action");
    for (int i = 0; i < 3; ++i) o.command(UiCommand::Down, store.active());
    o.command(UiCommand::Right, store.active());
    check(o.selected_action() == Action::Jump && o.selected_binding() == 1, "jump, secondary");
    Settings& live = store.active();
    o.command(UiCommand::Activate, live);
    check(o.capturing(), "waits");
    check(o.capture_key(Key::Esc, live).kind == UiAction::Kind::None && !o.capturing() && live.keys == Settings{}.keys, "Esc leaves it as it is");
    o.command(UiCommand::Activate, live);
    check(o.capture_key(Key::W, live).kind == UiAction::Kind::ControlsChanged && bound_key(live, Action::Jump, 1) == Key::W, "the key pressed is the key");
    o.command(UiCommand::Activate, live);
    check(o.capture_button(PadSlot::West, live).kind == UiAction::Kind::None && live.buttons == Settings{}.buttons, "no button on the page of the keys");
    o.command(UiCommand::Activate, live);
    o.tick(Overlay::kCaptureTime);
    check(!o.capturing(), "it does not wait for ever");
    check(o.command(UiCommand::Clear, live).kind == UiAction::Kind::ControlsChanged && bound_key(live, Action::Jump, 1) == Key::None, "clear");
    // By touch: a tap on a field, in the list and in the box that waits.
    ctx.touch = true;
    def::Canvas8 canvas{&def::font8};
    o.layout({0, 0, 780, 360}, live, ctx);
    const int y0 = o.row_bounds().y;
    check(y0 > 0, "the selected row has a target before drawing");
    o.tap(195 + 8 * 32, y0 + 5, live);
    check(o.capturing() && o.selected_binding() == 1, "a tap on the secondary field");
    o.capture_key(Key::B, live);
    o.tap(195 + 8 * 16, y0 + 5, live);
    check(o.capturing() && o.selected_binding() == 0, "and on the primary one");
    o.tap(780 / 2, 360 / 2 + 86 / 2 - 15, live);
    check(!o.capturing() && bound_key(live, Action::Jump, 0) == Key::None && bound_key(live, Action::Jump, 1) == Key::B, "Clear in the box");
    // Reset is the last row that can be chosen.
    while (o.selected_action() != Action::Pause) o.command(UiCommand::Down, live);
    o.command(UiCommand::Down, live);
    check(o.command(UiCommand::Activate, live).kind == UiAction::Kind::ControlsChanged && live.keys == Settings{}.keys, "reset");
    // A small screen: dragging moves the list, the selection stays in sight.
    o.layout({0, 0, 420, 150}, live, ctx);
    o.command(UiCommand::NextTab, live);
    check(o.selected_action() == Action::Jump, "the gamepad's first row");
    o.scroll(-3);
    check(o.selected_action() != Action::Jump, "dragged away");
    o.scroll(20);
    ctx.touch = false;
    // Nothing on these pages is cut off in the default window.
    o.layout({0, 0, 480, 300}, live, ctx);
    check(o.tap(1, 1, store.active()).kind == UiAction::Kind::Close, "tap outside closes");
    check(o.command(UiCommand::Close, store.active()).kind == UiAction::Kind::Close, "close");
    // Small canvas: drawing stays inside.
    canvas.resize(160, 100);
    o.layout({0, 0, 160, 100}, live, ctx);
    o.draw(canvas, store.active(), ctx);

    PauseMenu p;
    open_pause(p);
    p.layout({0, 0, 480, 300}, 184, true);
    const auto resume = p.row_bounds(0);
    check(p.tap(resume.x + 1, resume.y + 1).kind == UiAction::Kind::Resume, "pause receives the first tap before drawing");
    check(p.command(UiCommand::Activate).kind == UiAction::Kind::Resume, "pause: resume first");
    p.command(UiCommand::Down);
    check(p.command(UiCommand::Activate).kind == UiAction::Kind::OpenSettings, "pause: settings");
    p.command(UiCommand::Down);
    check(p.command(UiCommand::Activate).kind == UiAction::Kind::Quit, "pause: quit");
    check(p.command(UiCommand::Close).kind == UiAction::Kind::Resume, "pause: back resumes");
}

void touch_math() {
    const float w = 1600, h = 900;
    TouchControls t;
    t.set_size(w, h);
    const TouchLayout& l = t.layout();
    const float r = l.stick.r;
    // Stick: inside the dead zone nothing; past the threshold a direction.
    t.down(1, 300, 600);
    check(t.poll() == TouchKeys{}, "stick at rest");
    t.move(1, 300 + 0.25f * r, 600);
    check(t.poll() == TouchKeys{}, "dead zone");
    t.move(1, 300 + 0.30f * r, 600);
    check(t.poll() == TouchKeys{}, "past the dead zone, below the threshold");
    t.move(1, 300 + 0.40f * r, 600);
    TouchKeys k = t.poll();
    check(k.right && !k.left && !k.up && !k.down, "right");
    t.move(1, 300 + 5 * r, 600);
    check(std::fabs(t.knob_x() - (300 + r)) < 0.01f, "knob stays on the ring");
    t.set_size(w, 1200);
    const float taller_radius = t.layout().stick.r;
    check(std::fabs(t.knob_x() - (300 + taller_radius)) < 0.01f,
          "an active stick is reclamped after resizing");
    t.set_size(w, h);
    // Up only while BASH is held.
    t.move(1, 300, 600 - r);
    k = t.poll();
    check(!k.up, "stick up alone does not jump");
    const auto at = [&l](TouchButton b) { return l.button(b); };
    t.down(2, at(TouchButton::Bash).x, at(TouchButton::Bash).y);
    k = t.poll();
    check(k.up && k.fire, "stick up with BASH");
    // JUMP wins over a crouch.
    t.move(1, 300, 600 + r);
    t.down(3, at(TouchButton::Jump).x, at(TouchButton::Jump).y);
    k = t.poll();
    check(k.up && !k.down, "jump cancels down");
    t.up(3);
    t.up(2);
    k = t.poll();
    check(!k.up && !k.fire && k.down, "released buttons that were seen are up at once");
    // A tap between two polls counts once.
    t.down(2, at(TouchButton::Bash).x, at(TouchButton::Bash).y);
    t.up(2);
    check(t.poll().fire && !t.poll().fire, "a tap between two polls is seen once");
    // The strike upwards is one button; it and the stick's crouch do not mix.
    t.down(2, at(TouchButton::BashUp).x, at(TouchButton::BashUp).y);
    k = t.poll();
    check(k.up && k.fire && !k.down, "the strike upwards");
    // A thumb rolls from one button to another: never both at once.
    t.move(2, at(TouchButton::Jump).x, at(TouchButton::Jump).y);
    k = t.poll();
    check(k.up && !k.fire, "rolled to JUMP");
    t.move(2, at(TouchButton::Bash).x, at(TouchButton::Bash).y);
    k = t.poll();
    check(!k.up && k.fire, "rolled to BASH");
    t.up(2);
    t.poll();
    // LOOK is there only when the hero can look; under a finger it stays.
    t.down(2, at(TouchButton::Look).x, at(TouchButton::Look).y);
    check(!t.poll().look && !t.shown(TouchButton::Look), "no LOOK when it is of no use");
    t.up(2);
    TouchOffer offer;
    offer.look = true;
    t.set_offer(offer);
    t.down(2, at(TouchButton::Look).x, at(TouchButton::Look).y);
    t.set_offer({});
    check(t.poll().look && t.shown(TouchButton::Look), "LOOK held");
    t.move(2, at(TouchButton::BashUp).x, at(TouchButton::BashUp).y);
    k = t.poll();
    check(k.look && !k.fire, "LOOK does not roll");
    t.up(2);
    t.poll();
    check(!t.shown(TouchButton::Look), "and goes when let go");
    // With the hang glider: no strikes, and the stick steers up as well.
    offer = {false, false, true};
    t.set_offer(offer);
    t.move(1, 300, 600 - r);
    k = t.poll();
    check(k.up && !k.fire && !t.shown(TouchButton::Bash) && !t.shown(TouchButton::BashUp) && t.shown(TouchButton::Jump), "flying");
    t.set_offer({});
    // On every shape of screen: inside it, apart from each other, clear of the stick's half and the menu corner.
    for (const auto& [sw, sh] : {std::pair{960.f, 720.f}, {1280.f, 720.f}, {2340.f, 1080.f}, {2560.f, 1080.f}, {1920.f, 1200.f}}) {
        const TouchLayout s = touch_layout(sw, sh);
        for (std::size_t i = 0; i < kTouchButtons; ++i) {
            if (s.hidden[i]) continue;
            const TouchCircle& c = s.buttons[i];
            check(c.x + c.r < sw && c.y + c.r < sh && c.y - c.r > 0 && c.x - c.r > s.zone_to, "button on the right half of the screen");
            for (std::size_t j = i + 1; j < kTouchButtons; ++j)
                check(std::hypot(c.x - s.buttons[j].x, c.y - s.buttons[j].y) > c.r + s.buttons[j].r, "buttons apart");
        }
        check(s.menu.x - s.menu.r > 0 && s.menu.y + 1.33f * s.menu.r < s.top_band + 0.02f * sh, "menu corner above the stick's zone");
    }
    // The top band and the right half do not take the stick.
    t.reset();
    t.down(4, 300, 0.05f * h);
    t.down(5, 0.6f * w, 0.5f * h);
    check(!t.stick_active(), "no stick from the top band or the right");

    MenuGestures g;
    g.down(1, 100, 100);
    g.up(1);
    MenuGestures::Result m = g.poll();
    check(m.fire && m.arrow == 0, "tap within one poll fires");
    check(!g.poll().fire, "one pulse per tap");
    g.down(1, 100, 100);
    g.down(2, 200, 200);
    g.up(2);
    check(!g.poll().fire, "second finger ignored");
    g.up(1);
    check(g.poll().fire, "owner's lift fires");
    g.set_swipe(true);
    g.down(1, 100, 100);
    g.move(1, 100, 100 + 0.07f * h, w, h);
    g.up(1);
    m = g.poll();
    check(!m.fire && m.arrow == 1, "swipe down: an arrow, no fire");
    g.set_swipe(false);
    g.down(1, 100, 100);
    g.move(1, 100, 100 + 0.2f * h, w, h);
    g.up(1);
    m = g.poll();
    check(m.fire && m.arrow == 0, "without swipes a drag is a tap");

    // The code keypad: every key is hit at its centre and types the digit the code screen reads.
    for (const auto& [kw, kh] : {std::pair{1600.0f, 900.0f}, std::pair{960.0f, 720.0f}, std::pair{720.0f, 1280.0f}}) {
        const CodeKeypad pad = code_keypad(kw, kh);
        check(pad.x0 >= 0 && pad.x0 + kCodeKeypadColumns * pad.key_w <= kw + 0.01f && pad.y0 > 0.5f * kh &&
                  pad.y0 + 2 * pad.key_h <= kh,
              "keypad inside the lower half of the window");
        for (int i = 0; i < kCodeKeypadKeys; ++i) {
            const float cx = pad.x0 + (static_cast<float>(i % kCodeKeypadColumns) + 0.5f) * pad.key_w;
            const float cy = pad.y0 + (static_cast<float>(i / kCodeKeypadColumns) + 0.5f) * pad.key_h;
            check(code_keypad_hit(pad, cx, cy) == i, "keypad key at its centre");
        }
        check(code_keypad_hit(pad, pad.x0 - 1, pad.y0 + 1) == -1 && code_keypad_hit(pad, pad.x0 + 1, pad.y0 - 1) == -1 &&
                  code_keypad_hit(pad, pad.x0 + kCodeKeypadColumns * pad.key_w + 1, pad.y0 + 1) == -1 &&
                  code_keypad_hit(pad, pad.x0 + 1, pad.y0 + 2 * pad.key_h + 1) == -1,
              "keypad misses outside");
    }
    // CodeScanCharTable gives each key's digit back.
    for (int i = 0; i < kCodeKeypadKeys; ++i) {
        const Key key = code_keypad_key(i);
        check(tables::kCodeScanCharTable[static_cast<std::size_t>(key)] == kCodeKeypadLabels[i], "keypad key types its digit");
    }
}

// The player's arrangement of the touch controls.
void touch_arrangement() {
    const float w = 2340, h = 1080;
    TouchArrangement a;
    const TouchLayout plain = touch_layout(w, h, a);
    // A place on the screen and back, everywhere, for both hands.
    for (const bool left : {false, true}) {
        a.left_handed = left;
        const TouchLayout l = touch_layout(w, h, a);
        for (const auto& [x, y] : {std::pair{300.f, 300.f}, {2000.f, 250.f}, {400.f, 800.f}, {1800.f, 850.f}, {1170.f, 540.f}}) {
            TouchArrangement moved = a;
            moved.spots[0] = touch_spot_at(l, x, y, a.spots[0]);
            const TouchCircle at = touch_layout(w, h, moved).button(TouchButton::Jump);
            check(std::hypot(at.x - x, at.y - y) < 1.5f, "a spot is where it was put");
        }
    }
    const TouchLayout mirrored = touch_layout(w, h, a);
    for (std::size_t i = 0; i < kTouchButtons; ++i)
        check(std::fabs(mirrored.buttons[i].x - (w - plain.buttons[i].x)) < 0.01f && mirrored.buttons[i].y == plain.buttons[i].y, "mirrored for the left hand");
    check(!mirrored.takes_stick(300, 800) && mirrored.takes_stick(w - 300, 800), "and so is the stick's side");

    TouchControls t;
    t.set_size(w, h);
    TouchArrangement b;
    b.spots[static_cast<std::size_t>(TouchPart::Bash)].hidden = true;
    b.spots[static_cast<std::size_t>(TouchPart::Pause)].hidden = false;
    b.look_always = true;
    b.fixed_stick = true;
    t.set_arrangement(b);
    const TouchLayout l = t.layout();
    check(!t.shown(TouchButton::Bash) && t.shown(TouchButton::Pause) && t.shown(TouchButton::Look), "hidden, shown, LOOK at all times");
    t.down(1, l.button(TouchButton::Bash).x, l.button(TouchButton::Bash).y);
    check(t.poll() == TouchKeys{}, "a hidden button does nothing");
    t.up(1);
    t.down(1, l.button(TouchButton::Pause).x, l.button(TouchButton::Pause).y);
    TouchKeys k = t.poll();
    check(k.pause && !k.up && !k.fire, "PAUSE");
    t.up(1);
    t.poll();
    // The fixed stick: only near its place, and it answers to where the thumb is on it.
    t.down(2, l.stick.x + 3 * l.stick.r, l.stick.y);
    check(!t.stick_active(), "the fixed stick is not taken from afar");
    t.up(2);
    t.down(2, l.stick.x + 0.8f * l.stick.r, l.stick.y);
    k = t.poll();
    check(k.right && t.base_x() == l.stick.x, "the fixed stick stays and gives a direction at once");
    t.set_arrangement(b);
    check(t.stick_active(), "the same arrangement again changes nothing");
    t.set_arrangement({});
    check(!t.stick_active(), "another one drops the fingers");

    // The settings file.
    const Settings defaults = default_settings(false);
    std::vector<std::string> warnings;
    SettingsDocument doc, again;
    check(parse_settings(R"({"version": 2, "touch_jump": "top_left 123 456 150", "touch_look": "bottom_right 160 760 100 hidden", "touch_menu": "top_right 90 90 80",
        "touch_stick": "bottom_left 350 300 120", "touch_opacity": 40, "touch_left_handed": true, "touch_fixed_stick": true})", defaults, doc, warnings) && warnings.empty(),
          "an arrangement is read");
    check(doc.values.touch.spots[0] == TouchSpot{false, false, 123, 456, 150, false} && doc.values.touch.spots[3].hidden && doc.values.touch.left_handed &&
              doc.values.touch.fixed_stick && !doc.values.touch.look_always && doc.values.touch_opacity == 40,
          "with everything in it");
    const std::string text = serialize_settings(doc);
    check(parse_settings(text, defaults, again, warnings) && again.values == doc.values && text.find("touch_bash") == std::string::npos, "and written, only what is changed");
    Settings s;
    for (const char* bad : {"", "middle 1 2 100", "top_left 1 2", "top_left 1 2 30", "top_left -1 2 100", "top_left 1 9999 100", "top_left 1 2 100 gone", "top_left 1 2x 100", "top_left  1 2 100"})
        check(!set_setting(s, touch_setting(TouchPart::Jump), bad) && s == Settings{}, "not a place");
    check(!set_setting(s, touch_setting(TouchPart::Menu), "top_left 100 100 100 hidden"), "the menu button cannot be hidden");
}

bool arrangement_sound(const TouchEditor& e) {
    const TouchLayout& l = e.layout();
    for (std::size_t i = 0; i < kTouchParts; ++i) {
        const auto p = static_cast<TouchPart>(i);
        const auto there = [&](TouchPart q) { return !e.arrangement().spots[static_cast<std::size_t>(q)].hidden && (q != TouchPart::Stick || e.arrangement().fixed_stick); };
        const TouchCircle& c = l.part(p);
        if (c.x - c.r < -0.6f || c.y - c.r < -0.6f || c.x + c.r > l.w + 0.6f || c.y + c.r > l.h + 0.6f) return false;
        for (std::size_t j = i + 1; j < kTouchParts; ++j) {
            const TouchCircle& o = l.part(static_cast<TouchPart>(j));
            if (there(p) && there(static_cast<TouchPart>(j)) && std::hypot(c.x - o.x, c.y - o.y) < c.r + o.r - 1.0f) return false;
        }
    }
    return true;
}

void touch_editor() {
    const float w = 2340, h = 1080;
    const int scale = ui_scale(2340, 1080, true);
    Settings s;
    TouchEditor e;
    using B = TouchEditor::Button;
    const auto spot = [&](TouchPart p) { return e.arrangement().spots[static_cast<std::size_t>(p)]; };
    const auto tap = [&](float x, float y) { e.down(x, y); return e.up(x, y); };
    const auto tap_part = [&](TouchPart p) { tap(e.layout().part(p).x, e.layout().part(p).y); };
    const auto drag = [&](TouchPart p, float x, float y) {
        const TouchCircle at = e.layout().part(p);
        e.down(at.x, at.y);
        for (int i = 1; i <= 20; ++i) e.move(at.x + (x - at.x) * static_cast<float>(i) / 20, at.y + (y - at.y) * static_cast<float>(i) / 20);
        e.up(x, y);
    };
    const auto press = [&](B b) {
        const def::Box r = e.button_rect(b);
        return tap(static_cast<float>((r.x + r.w / 2) * scale), static_cast<float>((r.y + r.h / 2) * scale));
    };
    e.open(s, w, h);
    for (std::size_t i = 0; i < static_cast<std::size_t>(B::Count); ++i) {
        const def::Box r = e.button_rect(static_cast<B>(i));
        check(r.x >= 0 && r.y >= 0 && (r.x + r.w) * scale <= w && (r.y + r.h) * scale <= h && r.h * scale >= 54,
              "the panel's buttons are on the screen and big enough");
    }
    check(arrangement_sound(e), "the default is sound");
    const auto before_drag = e.button_rect(B::Stronger);
    e.down(1170, 324);
    e.move(1290, 354);
    e.up(1290, 354);
    const auto after_drag = e.button_rect(B::Stronger);
    check(after_drag.x == before_drag.x + 120 / scale && after_drag.y == before_drag.y + 30 / scale,
          "toolbar targets move during a drag without drawing");
    press(B::Stronger);
    Settings edited;
    check(e.finish(true, edited) && edited.touch_opacity == 70, "tap after drag changes opacity before drawing");
    e.open(s, w, h);
    // A tap chooses, a trembling one too; a drag moves.
    tap_part(TouchPart::Jump);
    check(e.chosen() == TouchPart::Jump && e.arrangement() == TouchArrangement{}, "a tap chooses and moves nothing");
    drag(TouchPart::Jump, 1500, 900);
    check(std::hypot(e.layout().part(TouchPart::Jump).x - 1500, e.layout().part(TouchPart::Jump).y - 900) < 1.5f, "a drag moves");
    // Onto another one, and off the screen.
    const TouchCircle bash = e.layout().part(TouchPart::Bash);
    drag(TouchPart::Jump, bash.x, bash.y);
    check(arrangement_sound(e) && std::hypot(e.layout().part(TouchPart::Bash).x - bash.x, e.layout().part(TouchPart::Bash).y - bash.y) < 0.1f, "it stops at another one, which stays");
    drag(TouchPart::Jump, w + 500, h + 500);
    check(arrangement_sound(e), "it stays on the screen");
    // Sizes: one, then all.
    tap_part(TouchPart::Look);
    for (int i = 0; i < 30; ++i) press(B::Larger);
    check(spot(TouchPart::Look).size > 150 && spot(TouchPart::Jump).size == 100 && arrangement_sound(e), "larger, and the others make room");
    tap(1170, 60);
    check(e.chosen() == TouchPart::Count, "a tap beside them chooses none");
    for (int i = 0; i < 30; ++i) press(B::Larger);
    check(spot(TouchPart::Jump).size > 100 && arrangement_sound(e), "all larger, as far as there is room");
    for (int i = 0; i < 30; ++i) press(B::Smaller);
    check(spot(TouchPart::Look).size == TouchSpot::kMinSize && spot(TouchPart::Menu).size == TouchSpot::kMinSize && arrangement_sound(e), "all smaller, as far as it goes");
    // Hide and show; never the menu.
    tap_part(TouchPart::Bash);
    press(B::Hide);
    check(spot(TouchPart::Bash).hidden, "hidden");
    const TouchCircle look = e.layout().part(TouchPart::Look);
    drag(TouchPart::Bash, look.x, look.y);
    check(spot(TouchPart::Bash).hidden && arrangement_sound(e), "a hidden one may lie anywhere");
    press(B::Hide);
    check(!spot(TouchPart::Bash).hidden && arrangement_sound(e), "shown again, and moved clear");
    tap_part(TouchPart::Menu);
    press(B::Hide);
    check(!spot(TouchPart::Menu).hidden, "the menu button stays");
    // The rest of the panel.
    press(B::Stronger);
    press(B::LeftHanded);
    press(B::FixedStick);
    press(B::LookAlways);
    check(e.arrangement().left_handed && e.arrangement().fixed_stick && e.arrangement().look_always && arrangement_sound(e), "the switches");
    drag(TouchPart::Stick, 1900, 700);
    check(e.chosen() == TouchPart::Stick && arrangement_sound(e), "a fixed stick can be dragged");
    // Cancel and Done.
    check(press(B::Cancel) == TouchEditor::Result::Cancel && !e.finish(false, s) && s == Settings{} && !e.is_open(), "Cancel changes nothing");
    e.open(s, w, h);
    drag(TouchPart::Jump, 1500, 900);
    press(B::Fainter);
    check(press(B::Done) == TouchEditor::Result::Done && e.finish(true, s) && s.touch.spots[0] != TouchArrangement{}.spots[0] && s.touch_opacity == 50, "Done keeps it");
    e.open(s, w, h);
    press(B::Reset);
    check(e.arrangement() == TouchArrangement{} && e.finish(true, s) && s == Settings{}, "Reset");
    e.open(s, w, h);
    check(!e.finish(true, s), "nothing done, nothing to save");
    // Random work on every shape of screen leaves it sound, and every panel fits.
    u32 seed = 12345;
    const auto random = [&seed](int n) { seed = seed * 1664525u + 1013904223u; return static_cast<int>((seed >> 8) % static_cast<u32>(n)); };
    for (const auto& [sw, sh] : {std::pair{960, 544}, {960, 720}, {1280, 720}, {2340, 1080}, {2048, 1536}}) {
        const int k = ui_scale(sw, sh, true);
        e.open(Settings{}, static_cast<float>(sw), static_cast<float>(sh));
        for (int i = 0; i < 600; ++i) {
            const def::Box done = e.button_rect(B::Done), first = e.button_rect(B::Smaller);
            check(first.y >= 0 && (done.y + done.h) * k <= sh && (done.x + done.w) * k <= sw, "the panel fits");
            const auto x = static_cast<float>(random(sw)), y = static_cast<float>(random(sh));
            e.down(x, y);
            for (int m = random(6); m > 0; --m) e.move(static_cast<float>(random(sw + 200) - 100), static_cast<float>(random(sh + 200) - 100));
            e.up(static_cast<float>(random(sw)), static_cast<float>(random(sh)));
            if (i % 3 == 0) e.press(static_cast<B>(random(static_cast<int>(B::Reset))));
            if (!arrangement_sound(e)) {
                check(false, "random work leaves it sound");
                break;
            }
        }
    }
}

void progress_model(const std::filesystem::path& dir) {
    // Record rules: grows only, bonus rooms (level >= 10) ignored, the modes apart.
    Progress p;
    check(record_reached(p, 0, false) && p.beginner == 0 && p.expert == -1, "first level reached");
    check(record_reached(p, 3, false) && p.beginner == 3, "grows");
    check(!record_reached(p, 2, false) && !record_reached(p, 3, false) && p.beginner == 3, "never shrinks");
    check(!record_reached(p, 10, false) && !record_reached(p, 15, true) && !record_reached(p, -1, false) && p.beginner == 3 && p.expert == -1,
          "bonus levels ignored");
    check(record_reached(p, 1, true) && p.expert == 1 && p.beginner == 3, "modes separate");
    check(!record_reached(p, 8, false) && !record_reached(p, 9, false) && p.beginner == 3, "beginner levels 9 and 10 do not exist");
    {
        Progress e;
        check(record_reached(e, 9, true) && e.expert == 9 && record_reached(e, 7, false) && e.beginner == 7, "the last level of each mode");
    }

    // JSON: round trip, damaged text, clamping, wrong types.
    Progress q;
    check(parse_progress(serialize_progress(p), q) && q == p, "progress round trip");
    check(!parse_progress("{\"beginner\": 5", q) && q == Progress{}, "truncated = nothing reached");
    check(!parse_progress("not json", q) && q == Progress{}, "garbage = nothing reached");
    check(!parse_progress("{\"beginner\": [5]}", q) && q == Progress{}, "nested = damaged");
    check(parse_progress("{\"beginner\": 42, \"expert\": -7}", q) && q.beginner == 7 && q.expert == -1, "clamped to the mode's levels");
    check(parse_progress("{\"beginner\": 8, \"expert\": 42}", q) && q.beginner == 7 && q.expert == 9, "beginner ends at level 8, expert at 10");
    check(parse_progress("{\"beginner\": \"5\", \"expert\": 2.5, \"later\": true}", q) && q.beginner == -1 && q.expert == -1,
          "wrong types: not reached");
    check(parse_progress("{\"expert\": 4}", q) && q.beginner == -1 && q.expert == 4, "missing key: not reached");

    // The store: a missing file is nothing reached; a record saves; a damaged file loads as
    // nothing and is replaced by the next save; no temporary is left.
    const std::filesystem::path path = dir / "progress.json";
    std::filesystem::remove(path);
    ProgressStore store(path);
    store.load();
    check(store.progress() == Progress{}, "missing file");
    check(store.record(2, false) && std::filesystem::exists(path), "record saves");
    check(!store.record(1, false), "no growth, no save");
    ProgressStore again(path);
    again.load();
    check(again.progress().beginner == 2 && again.progress().expert == -1, "reloaded");
    check(!std::filesystem::exists(dir / "progress.json.tmp"), "no temporary left");
    write_file(path, "{\"beginner\": 4,,}");
    ProgressStore damaged(path);
    damaged.load();
    check(damaged.progress() == Progress{}, "damaged file = nothing reached");
    check(damaged.record(0, true) && read_file(path) == serialize_progress(damaged.progress()), "damaged file replaced");
    // Memory only.
    ProgressStore memory;
    memory.load();
    std::string error;
    check(memory.record(5, false) && memory.progress().beginner == 5 && memory.save(error) && memory.path().empty(), "memory-only store");
}

void level_select_model() {
    // Unlocking: a cell is unlocked when its index <= the mode's furthest level. Beginner has
    // eight cells (the game ends at the CASTLE picture after level 8), expert all ten.
    check(kBeginnerLevels == 8 && kExpertLevels == 10 && kLevelRows == 10, "eight beginner levels, ten expert");
    const Progress none;
    const Progress some{5, 2};
    const Progress all{7, 9};
    for (int i = 0; i < kLevelRows; ++i) {
        check(!level_unlocked(none, i, false) && !level_unlocked(none, i, true), "nothing unlocked");
        check(level_unlocked(some, i, false) == (i <= 5) && level_unlocked(some, i, true) == (i <= 2), "unlocked up to the furthest");
        check(level_unlocked(all, i, false) == (i < kBeginnerLevels) && level_unlocked(all, i, true), "beginner has eight cells");
        // Whatever a progress file says, a beginner level past the eighth is never offered.
        check(level_unlocked(Progress{9, 9}, i, false) == (i < kBeginnerLevels), "no beginner cell for levels 9 and 10");
    }

    LevelSelect ls;
    ls.open(some);
    check(ls.is_open() && ls.focus() == LevelSelect::Focus{false, false, 5}, "opens on the furthest beginner level");
    // Navigation: Down past the furthest unlocked cell goes to BACK (locked cells skipped).
    ls.command(UiCommand::Down);
    check(ls.focus().back, "down skips the locked cells to BACK");
    ls.command(UiCommand::Up);
    check(ls.focus() == LevelSelect::Focus{false, false, 5}, "up from BACK: the column's last unlocked cell");
    ls.command(UiCommand::Right);
    check(ls.focus() == LevelSelect::Focus{false, true, 2}, "right: the nearest unlocked expert cell");
    ls.command(UiCommand::Up);
    ls.command(UiCommand::Up);
    check(ls.focus() == LevelSelect::Focus{false, true, 0}, "up in a column");
    ls.command(UiCommand::Up);
    check(ls.focus().back, "up past the top: BACK");
    ls.command(UiCommand::Down);
    check(ls.focus() == LevelSelect::Focus{false, true, 0}, "down from BACK: the column's top");
    ls.command(UiCommand::Left);
    check(ls.focus() == LevelSelect::Focus{false, false, 0}, "left: back to beginner");
    UiAction a = ls.command(UiCommand::Activate);
    check(a.kind == UiAction::Kind::PickLevel && a.level == 0 && !a.expert, "activate picks");
    check(ls.command(UiCommand::Close).kind == UiAction::Kind::Close, "close");
    // Only beginner unlocked: Right stays.
    ls.open(Progress{1, -1});
    ls.command(UiCommand::Right);
    check(ls.focus() == LevelSelect::Focus{false, false, 1}, "right with no expert level: stays");
    // Nothing unlocked: BACK only.
    ls.open(none);
    check(ls.focus().back, "nothing unlocked: BACK");
    ls.command(UiCommand::Up);
    ls.command(UiCommand::Down);
    check(ls.focus().back && ls.command(UiCommand::Activate).kind == UiAction::Kind::Close, "BACK only");

    // Layout and taps, for the canvases of a 960x720 touch window and of a small one.
    for (const auto& [cw, ch] : {std::pair{480, 360}, std::pair{320, 240}}) {
        for (const bool touch : {true, false}) {
            ls.open(some);
            ls.layout({0, 0, cw, ch}, touch);
            const def::Box panel = ls.panel();
            const auto inside = [&](const def::Box& r) {
                return r.w > 0 && r.h >= 10 && r.x >= panel.x && r.y >= panel.y && r.x + r.w <= panel.x + panel.w && r.y + r.h <= panel.y + panel.h;
            };
            check(panel.x >= 0 && panel.y >= 0 && panel.x + panel.w <= cw && panel.y + panel.h <= ch, "panel inside the canvas");
            bool cells_inside = inside(ls.back_button());
            for (const bool expert : {false, true})
                for (int i = 0; i < level_count(expert); ++i) cells_inside = cells_inside && inside(ls.cell(i, expert));
            check(cells_inside, "cells and BACK inside the panel");
            check(ls.cell(9, true).y + ls.cell(9, true).h <= ls.back_button().y, "BACK below the cells");
            check(ls.cell(8, false).w == 0 && ls.cell(9, false).w == 0, "no beginner cells for levels 9 and 10");
            const auto centre = [](const def::Box& r) { return std::pair{r.x + r.w / 2, r.y + r.h / 2}; };
            auto [x, y] = centre(ls.cell(7, false));
            check(ls.tap(x, y).kind == UiAction::Kind::None && ls.is_open(), "tap on a locked cell: nothing");
            // Beside EXPERT LEVEL 9 and 10 the beginner column is empty.
            check(ls.tap(x, centre(ls.cell(9, true)).second).kind == UiAction::Kind::None && ls.is_open(), "tap below the beginner column: nothing");
            std::tie(x, y) = centre(ls.cell(3, true));
            check(ls.tap(x, y).kind == UiAction::Kind::None, "tap on a locked expert cell: nothing");
            std::tie(x, y) = centre(ls.cell(5, false));
            a = ls.tap(x, y);
            check(a.kind == UiAction::Kind::PickLevel && a.level == 5 && !a.expert, "tap on BEGINNER LEVEL 6");
            std::tie(x, y) = centre(ls.cell(2, true));
            a = ls.tap(x, y);
            check(a.kind == UiAction::Kind::PickLevel && a.level == 2 && a.expert, "tap on EXPERT LEVEL 3");
            std::tie(x, y) = centre(ls.back_button());
            check(ls.tap(x, y).kind == UiAction::Kind::Close, "tap on BACK closes");
            check(ls.tap(panel.x + 2, panel.y + panel.h / 2).kind == UiAction::Kind::None, "tap inside the panel between cells: nothing");
            if (panel.x > 0) check(ls.tap(panel.x - 1, 0).kind == UiAction::Kind::Close, "tap outside closes");
        }
    }

    // The pause dialog offers the level select only when asked to (on the game's menu).
    PauseMenu p;
    open_pause(p, true);
    check(p.item_count() == 4 && p.item_at(1).kind == UiAction::Kind::OpenLevelSelect, "pause: levels offered second");
    p.command(UiCommand::Down);
    check(p.command(UiCommand::Activate).kind == UiAction::Kind::OpenLevelSelect, "pause: opens the level select");
    p.command(UiCommand::Down);
    check(p.command(UiCommand::Activate).kind == UiAction::Kind::OpenSettings, "pause: then settings");
    open_pause(p, false);
    check(p.item_count() == 3, "pause: not offered elsewhere");
    p.close();
    open_pause(p, false, true);
    check(p.item_count() == 5 && p.item_at(2).kind == UiAction::Kind::LoseLife && p.item_at(3).kind == UiAction::Kind::EndGame, "pause: a live game can be given up");
    def::Canvas8 canvas{&def::font8};
    canvas.resize(320, 240);
    open_pause(p, true);
    p.layout({0, 0, 320, 240}, 184, true);
    p.draw(canvas);

    // The menu's two buttons: side by side, the same size, inside the window.
    for (const auto& [w, h] : {std::pair{960.0f, 720.0f}, std::pair{1600.0f, 900.0f}, std::pair{720.0f, 1280.0f}}) {
        // BACK on the code screen: inside, clear of the keypad and of the menu button in either corner.
        for (const bool menu_right : {false, true}) {
            TouchArrangement arrangement;
            arrangement.spots[static_cast<std::size_t>(TouchPart::Menu)].right = menu_right;
            const TouchLayout tl = touch_layout(w, h, arrangement);
            const TouchButtonRect b = code_back_button(tl);
            check(b.x >= 0 && b.y >= 0 && b.x + b.w <= w && b.y + b.h < code_keypad(w, h).y0, "BACK is on the screen above the keypad");
            bool clear = true;
            for (float y = b.y; y <= b.y + b.h; y += 1)
                for (float x = b.x; x <= b.x + b.w; x += 1) clear = clear && !touch_hits(tl.menu, x, y);
            check(clear, "BACK and the menu button do not touch");
        }
        const TouchButtonRect c = menu_continue_button(w, h), k = menu_code_button(w, h);
        check(c.w == k.w && c.h == k.h && c.y == k.y && c.x + c.w < k.x && c.x >= 0 && k.x + k.w <= w && c.y + c.h <= h,
              "menu buttons side by side");
    }
}

}  // namespace

int main(int argc, char** argv) {
    const std::filesystem::path dir = argc > 1 ? argv[1] : std::filesystem::temp_directory_path() / "pre2_app_model_test";
    std::filesystem::create_directories(dir);
    settings_values();
    settings_json(dir);
    const auto fixture = std::filesystem::path(__FILE__).parent_path() / "settings-before.json";
    SettingsDocument saved;
    std::vector<std::string> warnings;
    check(load_settings(fixture, {}, saved, warnings) == LoadResult::loaded && warnings.empty() &&
              saved.values.window_scale == 4 && serialize_settings(saved) == read_file(fixture),
          "round-trip settings written by a479b74");
    settings_version_1(dir);
    controls_model();
    display_layout();
    overlay_model(dir);
    touch_math();
    touch_arrangement();
    touch_editor();
    progress_model(dir);
    level_select_model();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("app model tests passed\n");
    return 0;
}
