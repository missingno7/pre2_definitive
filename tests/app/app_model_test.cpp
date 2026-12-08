// App-layer models that need no game files: the settings record and its JSON file (round trip,
// precedence, unknown keys, invalid values, limits, atomic replacement), the display layout, the
// overlay model (navigation, a row edit saves only its field) and the touch math (stick
// thresholds, up only with BASH, edge-driven taps).
//
// Usage: pre2-app-model-test <scratch folder>. Exit 0 = pass.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "app/display_layout.hpp"
#include "app/overlay.hpp"
#include "app/settings.hpp"
#include "app/touch_controls.hpp"
#include "app/ui_canvas.hpp"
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
    check(!set_setting(s, SettingId::CameraTau, "0") && set_setting(s, SettingId::CameraTau, "10") && s.camera_tau == 10, "tau (0,10]");
    check(set_setting(s, SettingId::Hud, "none") && s.hud == render::HudLayout::None, "hud none");
    check(set_setting(s, pad_setting(PadSlot::South), "give_up") && s.pad_at(PadSlot::South) == PadAction::GiveUp, "pad action");
    SettingId id{};
    check(find_setting("frame-cap", id) && id == SettingId::FrameCap, "option name");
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
    doc.values.camera_tau = 0.3;
    doc.values.volume = 40;
    doc.values.pad_at(PadSlot::West) = PadAction::Look;
    const std::string with_unknown = R"({"future": {"a": [1, 2, {"b": null}]}, "mode": "enhanced", "camera_tau": 0.3,
        "volume": 40, "pad_west": "look", "note": "caf\u00e9"})";
    check(parse_settings(with_unknown, defaults, doc, warnings), "parse with unknown");
    check(doc.unknown.size() == 2 && doc.unknown[0].raw_value == R"({"a": [1, 2, {"b": null}]})" && doc.unknown[1].key == "note",
          "unknown members kept");
    SettingsDocument again;
    check(parse_settings(serialize_settings(doc), defaults, again, warnings), "reparse");
    check(again.values == doc.values && again.unknown.size() == 2 && again.unknown[0].raw_value == doc.unknown[0].raw_value &&
              again.unknown[1].raw_value == "\"caf\\u00e9\"",
          "round trip");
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
    check(parse_settings(R"({"version": 2, "mute": true})", defaults, doc, warnings) && doc.keep_file && doc.values.mute, "newer version");

    // The store: defaults < file < command line; commit saves only the edited field; unknown
    // keys survive a save; the save replaces the old file.
    const std::filesystem::path path = dir / "settings.json";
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
    check(load_settings(path, defaults, saved, warnings) == LoadResult::Loaded, "reload");
    check(saved.values.mute && saved.values.volume == 70 && saved.values.mode == Mode::Enhanced, "only the edited field saved");
    check(saved.unknown.size() == 1 && saved.unknown[0].raw_value == "[true]", "unknown key written back");
    store.active().filter = Filter::Linear;
    check(store.commit(SettingId::Filter), "second commit replaces the file");
    check(load_settings(path, defaults, saved, warnings) == LoadResult::Loaded && saved.values.filter == Filter::Linear && saved.values.mute,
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
    s.interpolate = s.smooth_camera = s.smooth_transitions = true;
    const render::PresenterSettings f = presenter_settings(s, 1920, 1080);
    check(!f.interpolation && !f.smooth_camera && !f.smooth_transitions && f.width == 320, "faithful forces everything off");
    check(std::fabs(frame_pixel_aspect(s, 356, 200) - 5.0 / 6.0) < 1e-12 && frame_pixel_aspect(s, 640, 480) == 1.0, "pixel aspect");
    s.pixel_aspect = PixelAspect::Square;
    check(frame_pixel_aspect(s, 320, 200) == 1.0, "square");
    int w = 0, h = 0;
    window_size_for(Settings{}, w, h);
    check(w == 960 && h == 720, "default window 960x720");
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
    check(o.tab() == OverlayTab::Display && o.selected() == SettingId::Fullscreen, "opens on the first row");
    o.command(UiCommand::Up, store.active(), ctx);
    check(o.selected() == SettingId::PixelAspect, "up wraps");
    o.command(UiCommand::NextTab, store.active(), ctx);
    check(o.tab() == OverlayTab::Enhancements && o.selected() == SettingId::Mode, "next tab");
    o.command(UiCommand::Down, store.active(), ctx);
    const UiAction a = o.command(UiCommand::Right, store.active(), ctx);
    check(a.kind == UiAction::Kind::Changed && a.id == SettingId::Aspect && store.active().aspect == Aspect::R16x10, "edit aspect");
    store.commit(a.id);
    SettingsDocument saved;
    std::vector<std::string> warnings;
    load_settings(path, default_settings(false), saved, warnings);
    check(saved.values.aspect == Aspect::R16x10 && saved.values.mode == Mode::Faithful, "row edit saves only its field");
    // Unavailable rows cannot be edited.
    store.active().mode = Mode::Faithful;
    o.command(UiCommand::Down, store.active(), ctx);   // interpolation
    check(o.selected() == SettingId::Interpolate && o.command(UiCommand::Activate, store.active(), ctx).kind == UiAction::Kind::None,
          "faithful blocks interpolation");
    check(!row_unavailable(SettingId::Interpolate, store.active(), ctx).empty(), "with a reason");
    ctx.audio_available = false;
    check(!row_unavailable(SettingId::Volume, store.active(), ctx).empty(), "no audio reason");
    // Controls: information rows are skipped; the pad rows edit the mapping.
    o.command(UiCommand::PrevTab, store.active(), ctx);
    check(o.tab() == OverlayTab::Display, "prev tab");
    o.command(UiCommand::PrevTab, store.active(), ctx);
    o.command(UiCommand::PrevTab, store.active(), ctx);
    check(o.tab() == OverlayTab::Audio, "prev tab wraps");
    o.command(UiCommand::NextTab, store.active(), ctx);
    check(o.tab() == OverlayTab::Controls && o.selected() == pad_setting(PadSlot::South), "first editable control row");
    // Drawing and taps: a tap on a row's right side steps forward, outside closes.
    UiCanvas canvas;
    canvas.resize(480, 360);
    o.draw(canvas, store.active(), ctx);
    const PadAction before = store.active().pad_at(PadSlot::South);
    bool tapped = false;
    for (int y = 0; y < 360 && !tapped; ++y) {
        // The selected row is the highlighted one: find it by its colour at the panel's left edge.
        if (canvas.at(70, y) == argb(0x3A4A70)) {
            const UiAction t = o.tap(400, y + 2, store.active(), ctx);
            tapped = t.kind == UiAction::Kind::Changed && t.id == pad_setting(PadSlot::South);
        }
    }
    check(tapped && store.active().pad_at(PadSlot::South) != before, "tap edits the row");
    check(o.tap(1, 1, store.active(), ctx).kind == UiAction::Kind::Close, "tap outside closes");
    check(o.command(UiCommand::Close, store.active(), ctx).kind == UiAction::Kind::Close, "close");
    // Small canvas: drawing stays inside.
    canvas.resize(160, 100);
    o.draw(canvas, store.active(), ctx);

    PauseMenu p;
    p.open();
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
    const float r = l.stick_radius;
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
    // Up only while BASH is held.
    t.move(1, 300, 600 - r);
    k = t.poll();
    check(!k.up, "stick up alone does not jump");
    t.down(2, l.bash_x, l.bash_y);
    k = t.poll();
    check(k.up && k.fire, "stick up with BASH");
    // JUMP wins over a crouch.
    t.move(1, 300, 600 + r);
    t.down(3, l.jump_x, l.jump_y);
    k = t.poll();
    check(k.up && !k.down, "jump cancels down");
    // A tap between two polls counts once.
    t.up(3);
    t.up(2);
    k = t.poll();
    check(k.up && k.fire, "released buttons seen once");
    k = t.poll();
    check(!k.fire && k.down, "then released");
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

}  // namespace

int main(int argc, char** argv) {
    const std::filesystem::path dir = argc > 1 ? argv[1] : std::filesystem::temp_directory_path() / "pre2_app_model_test";
    std::filesystem::create_directories(dir);
    settings_values();
    settings_json(dir);
    display_layout();
    overlay_model(dir);
    touch_math();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("app model tests passed\n");
    return 0;
}
