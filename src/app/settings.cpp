#include "app/settings.hpp"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>

#include "app/controls.hpp"
#include "core/replace_file.hpp"

namespace pre2::app {

namespace {

// ---- the field table: one entry per setting --------------------------------------------------

enum class Kind : u8 { Choice, Bool, Int, Key, Button, Spot };

struct Field {
    const char* key;
    const char* label;
    Kind kind;
    const char* const* choices;
    int count;      // choices
    double min, max;
    const char* help = "";
};

constexpr const char* kModes[] = {"faithful", "enhanced", "widescreen"};
constexpr const char* kAspects[] = {"16:9", "16:10", "21:9", "window"};
constexpr const char* kHuds[] = {"anchored", "left", "centre", "right", "none"};
constexpr render::HudLayout kHudValues[] = {render::HudLayout::Anchored, render::HudLayout::Left, render::HudLayout::Centre,
                                            render::HudLayout::Right, render::HudLayout::None};
constexpr const char* kBackdrops[] = {"black", "mirror", "stretch"};
constexpr const char* kFilters[] = {"nearest", "linear"};
constexpr const char* kPixelAspects[] = {"square", "crt"};
constexpr const char* kAudioModes[] = {"original", "enhanced"};
constexpr const char* kSimulations[] = {"classic", "widescreen"};
#define PRE2_CHOICE(key, label, list, help) {key, label, Kind::Choice, list, static_cast<int>(std::size(list)), 0, 0, help}
#define PRE2_KEY(key) {key, "", Kind::Key, nullptr, 0, 0, 0}, {key "_2", "", Kind::Key, nullptr, 0, 0, 0}
#define PRE2_SPOT(key) {key, "", Kind::Spot, nullptr, 0, 0, 0}
#define PRE2_BUTTON(key) {key, "", Kind::Button, nullptr, 0, 0, 0}, {key "_2", "", Kind::Button, nullptr, 0, 0, 0}

constexpr Field kFields[kSettingCount] = {
    PRE2_CHOICE("mode", "Mode", kModes, "The original picture, or a smoother, wider one"),
    PRE2_CHOICE("aspect", "Wide aspect", kAspects, "How wide the widescreen picture is"),
    {"interpolate", "Interpolation", Kind::Bool, nullptr, 0, 0, 1, "Movement between the game's 24 pictures/s"},
    {"modern_camera", "Modern camera", Kind::Bool, nullptr, 0, 0, 1, "Follows closely and looks ahead"},
    {"smooth_transitions", "Smooth transitions", Kind::Bool, nullptr, 0, 0, 1, "Wipes between screens without steps"},
    {"smooth_fades", "Smooth palette fades", Kind::Bool, nullptr, 0, 0, 1, "Fades without steps"},
    {"run_ahead", "Run-ahead (no delay)", Kind::Bool, nullptr, 0, 0, 1, "Smooth picture without its delay"},
    PRE2_CHOICE("hud", "HUD layout", kHuds, "Where lives, score and energy are"),
    PRE2_CHOICE("backdrop", "Wide backdrop", kBackdrops, "What fills the sides of pictures"),
    {"fullscreen", "Fullscreen", Kind::Bool, nullptr, 0, 0, 1, "Alt+Enter does it as well"},
    {"window_scale", "Window scale", Kind::Int, nullptr, 0, 1, 6, "Size of the window"},
    {"vsync", "Vsync", Kind::Bool, nullptr, 0, 0, 1, "No torn picture"},
    {"frame_cap", "Frame cap", Kind::Int, nullptr, 0, 0, 1000, "Most pictures shown in a second"},
    {"integer_scaling", "Integer scaling", Kind::Bool, nullptr, 0, 0, 1, "All pixels equally big, wider borders"},
    PRE2_CHOICE("filter", "Filter", kFilters, "Nearest: sharp pixels, linear: soft"),
    PRE2_CHOICE("pixel_aspect", "Pixel shape", kPixelAspects, "crt: taller, as on a monitor of 1993"),
    {"volume", "Volume (%)", Kind::Int, nullptr, 0, 0, 100, "Of everything"},
    {"mute", "Mute", Kind::Bool, nullptr, 0, 0, 1, "No sound"},
    PRE2_CHOICE("audio", "Audio", kAudioModes, "The same notes, mixed in stereo or as 1993"),
    {"music_volume", "Music volume", Kind::Int, nullptr, 0, 0, 100, "With the enhanced audio"},
    {"effects_volume", "Effects volume", Kind::Int, nullptr, 0, 0, 100, "With the enhanced audio"},
    {"spatial_effects", "Spatial effects", Kind::Bool, nullptr, 0, 0, 1, "Sounds come from where they happen"},
    PRE2_CHOICE("simulation", "Simulation", kSimulations, "How far the game itself can see"),
    {"responsive_controls", "Responsive controls", Kind::Bool, nullptr, 0, 0, 1, "Short taps and early presses count"},
    {"skip_intro", "Skip intro", Kind::Bool, nullptr, 0, 0, 1, "A strike ends the two title screens"},
    {"menu_music", "Menu music comes back", Kind::Bool, nullptr, 0, 0, 1, "Off: PASSWORD's goes on, as in 1993"},
    {"stick_jumps", "Stick up jumps", Kind::Bool, nullptr, 0, 0, 1, "Off: the stick aims, only buttons jump"},
    {"touch_opacity", "How solid they are (%)", Kind::Int, nullptr, 0, 20, 100, "The touch controls: faint or easy to see"},
    {"touch_left_handed", "Left-handed", Kind::Bool, nullptr, 0, 0, 1, "Buttons on the left, the stick on the right"},
    {"touch_look_always", "Always show LOOK", Kind::Bool, nullptr, 0, 0, 1, "Off: only while it is of use"},
    {"touch_fixed_stick", "Stick stays in one place", Kind::Bool, nullptr, 0, 0, 1, "Off: it comes to where the thumb lands"},
    PRE2_SPOT("touch_jump"),
    PRE2_SPOT("touch_bash"),
    PRE2_SPOT("touch_bash_up"),
    PRE2_SPOT("touch_look"),
    PRE2_SPOT("touch_pause"),
    PRE2_SPOT("touch_menu"),
    PRE2_SPOT("touch_stick"),
    PRE2_KEY("key_left"),
    PRE2_KEY("key_right"),
    PRE2_KEY("key_down"),
    PRE2_KEY("key_jump"),
    PRE2_KEY("key_strike"),
    PRE2_KEY("key_strike_up"),
    PRE2_KEY("key_look"),
    PRE2_KEY("key_pause"),
    PRE2_BUTTON("button_jump"),
    PRE2_BUTTON("button_strike"),
    PRE2_BUTTON("button_strike_up"),
    PRE2_BUTTON("button_look"),
    PRE2_BUTTON("button_pause"),
    PRE2_BUTTON("button_menu"),
};

#undef PRE2_BUTTON
#undef PRE2_SPOT
#undef PRE2_KEY
#undef PRE2_CHOICE

const Field& field(SettingId id) { return kFields[static_cast<std::size_t>(id)]; }

// The menu's stops for the settings with a wide range.
constexpr int kCapStops[] = {0, 30, 60, 75, 120, 144, 165, 240};

int hud_index(render::HudLayout h) {
    for (int i = 0; i < static_cast<int>(std::size(kHudValues)); ++i)
        if (kHudValues[i] == h) return i;
    return 0;
}

// The place of `id` in the group of bindings that begins at `first` (huge when before it).
std::size_t binding(SettingId id, SettingId first) { return static_cast<std::size_t>(id) - static_cast<std::size_t>(first); }

// A touch control's place as one number (37 bits) and back.
double spot_number(const TouchSpot& t) {
    return static_cast<double>((((static_cast<u64>(t.x) << 16 | t.y) << 8 | t.size) << 3) | (t.right ? 4u : 0u) | (t.bottom ? 2u : 0u) | (t.hidden ? 1u : 0u));
}
TouchSpot spot_of(double v) {
    const auto n = static_cast<u64>(v);
    return {(n & 4) != 0, (n & 2) != 0, static_cast<u16>(n >> 27), static_cast<u16>(n >> 11), static_cast<u8>(n >> 3), (n & 1) != 0};
}

// "bottom_right 200 250 100", then " hidden": the corner, the distance from it, the size.
std::string spot_text(const TouchSpot& t) {
    return std::string(t.bottom ? "bottom" : "top") + (t.right ? "_right " : "_left ") + std::to_string(t.x) + " " + std::to_string(t.y) + " " +
           std::to_string(t.size) + (t.hidden ? " hidden" : "");
}
bool parse_spot(std::string_view text, TouchSpot& t) {
    std::vector<std::string_view> words;
    for (std::size_t at = 0; at <= text.size();) {
        const std::size_t end = std::min(text.find(' ', at), text.size());
        words.push_back(text.substr(at, end - at));
        at = end + 1;
    }
    if (words.size() != 4 && !(words.size() == 5 && words[4] == "hidden")) return false;
    TouchSpot r;
    r.hidden = words.size() == 5;
    r.bottom = words[0].substr(0, 7) == "bottom_";
    r.right = words[0] == "bottom_right" || words[0] == "top_right";
    if (!r.right && words[0] != "bottom_left" && words[0] != "top_left") return false;
    int n[3];
    for (std::size_t i = 0; i < 3; ++i) {
        const std::string_view w = words[i + 1];
        const auto [end, error] = std::from_chars(w.data(), w.data() + w.size(), n[i]);
        if (error != std::errc{} || end != w.data() + w.size()) return false;
    }
    if (n[0] < 0 || n[0] > TouchSpot::kMost || n[1] < 0 || n[1] > TouchSpot::kMost || n[2] < TouchSpot::kMinSize || n[2] > TouchSpot::kMaxSize) return false;
    r.x = static_cast<u16>(n[0]);
    r.y = static_cast<u16>(n[1]);
    r.size = static_cast<u8>(n[2]);
    t = r;
    return true;
}

// Every field as a number (choice index, 0/1, integer, real) and back: the one place that knows
// which member a setting is.
double get_value(const Settings& s, SettingId id) {
    switch (id) {
        case SettingId::Mode: return static_cast<double>(s.mode);
        case SettingId::Aspect: return static_cast<double>(s.aspect);
        case SettingId::Interpolate: return s.interpolate;
        case SettingId::ModernCamera: return s.modern_camera;
        case SettingId::SmoothTransitions: return s.smooth_transitions;
        case SettingId::SmoothFades: return s.smooth_fades;
        case SettingId::RunAhead: return s.run_ahead;
        case SettingId::Hud: return hud_index(s.hud);
        case SettingId::Backdrop: return static_cast<double>(s.backdrop);
        case SettingId::Fullscreen: return s.fullscreen;
        case SettingId::WindowScale: return s.window_scale;
        case SettingId::Vsync: return s.vsync;
        case SettingId::FrameCap: return s.frame_cap;
        case SettingId::IntegerScaling: return s.integer_scaling;
        case SettingId::Filter: return static_cast<double>(s.filter);
        case SettingId::PixelAspect: return static_cast<double>(s.pixel_aspect);
        case SettingId::Volume: return s.volume;
        case SettingId::Mute: return s.mute;
        case SettingId::Audio: return static_cast<double>(s.audio);
        case SettingId::MusicVolume: return s.music_volume;
        case SettingId::EffectsVolume: return s.effects_volume;
        case SettingId::SpatialEffects: return s.spatial_effects;
        case SettingId::Simulation: return static_cast<double>(s.simulation);
        case SettingId::ResponsiveControls: return s.responsive_controls;
        case SettingId::SkipIntro: return s.skip_intro;
        case SettingId::MenuMusic: return s.menu_music;
        case SettingId::StickJumps: return s.stick_jumps;
        case SettingId::TouchOpacity: return s.touch_opacity;
        case SettingId::TouchLeftHanded: return s.touch.left_handed;
        case SettingId::TouchLookAlways: return s.touch.look_always;
        case SettingId::TouchFixedStick: return s.touch.fixed_stick;
        default: break;
    }
    if (const std::size_t t = binding(id, SettingId::TouchFirst); t < kTouchParts) return spot_number(s.touch.spots[t]);
    if (const std::size_t k = binding(id, SettingId::KeyFirst); k < kKeyActions * kBindings)
        return static_cast<double>(s.keys[k / kBindings][k % kBindings]);
    if (const std::size_t b = binding(id, SettingId::ButtonFirst); b < kButtonActions * kBindings)
        return static_cast<double>(s.buttons[b / kBindings][b % kBindings]);
    return 0.0;
}

void put_value(Settings& s, SettingId id, double v) {
    const int i = binding(id, SettingId::TouchFirst) < kTouchParts ? 0 : static_cast<int>(v);
    switch (id) {
        case SettingId::Mode: s.mode = static_cast<Mode>(i); return;
        case SettingId::Aspect: s.aspect = static_cast<Aspect>(i); return;
        case SettingId::Interpolate: s.interpolate = i != 0; return;
        case SettingId::ModernCamera: s.modern_camera = i != 0; return;
        case SettingId::SmoothTransitions: s.smooth_transitions = i != 0; return;
        case SettingId::SmoothFades: s.smooth_fades = i != 0; return;
        case SettingId::RunAhead: s.run_ahead = i != 0; return;
        case SettingId::Hud: s.hud = kHudValues[i]; return;
        case SettingId::Backdrop: s.backdrop = static_cast<render::BackdropPolicy>(i); return;
        case SettingId::Fullscreen: s.fullscreen = i != 0; return;
        case SettingId::WindowScale: s.window_scale = i; return;
        case SettingId::Vsync: s.vsync = i != 0; return;
        case SettingId::FrameCap: s.frame_cap = i; return;
        case SettingId::IntegerScaling: s.integer_scaling = i != 0; return;
        case SettingId::Filter: s.filter = static_cast<Filter>(i); return;
        case SettingId::PixelAspect: s.pixel_aspect = static_cast<PixelAspect>(i); return;
        case SettingId::Volume: s.volume = i; return;
        case SettingId::Mute: s.mute = i != 0; return;
        case SettingId::Audio: s.audio = static_cast<AudioMode>(i); return;
        case SettingId::MusicVolume: s.music_volume = i; return;
        case SettingId::EffectsVolume: s.effects_volume = i; return;
        case SettingId::SpatialEffects: s.spatial_effects = i != 0; return;
        case SettingId::Simulation: s.simulation = static_cast<Simulation>(i); return;
        case SettingId::ResponsiveControls: s.responsive_controls = i != 0; return;
        case SettingId::SkipIntro: s.skip_intro = i != 0; return;
        case SettingId::MenuMusic: s.menu_music = i != 0; return;
        case SettingId::StickJumps: s.stick_jumps = i != 0; return;
        case SettingId::TouchOpacity: s.touch_opacity = i; return;
        case SettingId::TouchLeftHanded: s.touch.left_handed = i != 0; return;
        case SettingId::TouchLookAlways: s.touch.look_always = i != 0; return;
        case SettingId::TouchFixedStick: s.touch.fixed_stick = i != 0; return;
        default: break;
    }
    if (const std::size_t t = binding(id, SettingId::TouchFirst); t < kTouchParts) s.touch.spots[t] = spot_of(v);
    else if (const std::size_t k = binding(id, SettingId::KeyFirst); k < kKeyActions * kBindings)
        s.keys[k / kBindings][k % kBindings] = static_cast<Key>(i);
    else if (const std::size_t b = binding(id, SettingId::ButtonFirst); b < kButtonActions * kBindings)
        s.buttons[b / kBindings][b % kBindings] = static_cast<PadSlot>(i);
}

bool valid_number(SettingId id, double v) {
    const Field& f = field(id);
    if (!std::isfinite(v)) return false;
    return v >= f.min && v <= f.max && v == std::floor(v);
}

bool parse_number(std::string_view text, double& v) {
    if (text.empty() || text.size() > 64 || text.front() == ' ' || text.front() == '+') return false;
    const std::string s(text);
    char* end = nullptr;
    errno = 0;
    v = std::strtod(s.c_str(), &end);
    return end == s.c_str() + s.size() && errno == 0 && std::isfinite(v);
}

}  // namespace

// ---- values -------------------------------------------------------------------------------------

Settings::Settings() {
    for (std::size_t i = 0; i < kKeyActions; ++i) keys[i] = default_keys(static_cast<Action>(i));
    for (std::size_t i = 0; i < kButtonActions; ++i) buttons[i] = default_buttons(static_cast<Action>(static_cast<std::size_t>(Action::Jump) + i));
}

Settings default_settings(bool touch_device) {
    Settings s;
    if (touch_device) {
        s.mode = Mode::Widescreen;
        s.aspect = Aspect::Window;
        s.interpolate = true;
        s.smooth_transitions = true;
        s.smooth_fades = true;
        s.fullscreen = true;
        s.skip_intro = true;
    }
    return s;
}

const char* setting_key(SettingId id) { return id < SettingId::Count ? field(id).key : ""; }
const char* setting_label(SettingId id) { return id < SettingId::Count ? field(id).label : ""; }
const char* setting_help(SettingId id) { return id < SettingId::Count ? field(id).help : ""; }

bool find_setting(std::string_view key, SettingId& id) {
    for (std::size_t i = 0; i < kSettingCount; ++i) {
        const std::string_view k = kFields[i].key;
        if (k.size() != key.size()) continue;
        bool same = true;
        for (std::size_t c = 0; c < k.size() && same; ++c) same = k[c] == key[c] || (k[c] == '_' && key[c] == '-');
        if (same) {
            id = static_cast<SettingId>(i);
            return true;
        }
    }
    return false;
}

bool set_setting(Settings& s, SettingId id, std::string_view text) {
    if (id >= SettingId::Count) return false;
    const Field& f = field(id);
    switch (f.kind) {
        case Kind::Choice:
            for (int i = 0; i < f.count; ++i) {
                if (text == f.choices[i]) {
                    put_value(s, id, i);
                    return true;
                }
            }
            return false;
        case Kind::Bool:
            if (text == "true" || text == "on" || text == "1") put_value(s, id, 1);
            else if (text == "false" || text == "off" || text == "0") put_value(s, id, 0);
            else return false;
            return true;
        case Kind::Int: {
            double v = 0;
            if (!parse_number(text, v) || !valid_number(id, v)) return false;
            put_value(s, id, v);
            return true;
        }
        case Kind::Key: {
            Key k{};
            if (!find_key(text, k) || (k != Key::None && !key_can_be_bound(k))) return false;
            put_value(s, id, static_cast<double>(k));
            return true;
        }
        case Kind::Spot: {
            TouchSpot t;
            if (!parse_spot(text, t) || (t.hidden && id == touch_setting(TouchPart::Menu))) return false;
            put_value(s, id, spot_number(t));
            return true;
        }
        case Kind::Button: {
            PadSlot b{};
            if (!find_button(text, b)) return false;
            put_value(s, id, static_cast<double>(b));
            return true;
        }
    }
    return false;
}

std::string setting_text(const Settings& s, SettingId id) {
    if (id >= SettingId::Count) return {};
    const Field& f = field(id);
    const double v = get_value(s, id);
    switch (f.kind) {
        case Kind::Choice: {
            const int i = static_cast<int>(v);
            return i >= 0 && i < f.count ? f.choices[i] : "";
        }
        case Kind::Bool: return v != 0 ? "true" : "false";
        case Kind::Int: return std::to_string(static_cast<long>(v));
        case Kind::Key: return key_name(static_cast<Key>(static_cast<int>(v)));
        case Kind::Spot: return spot_text(spot_of(v));
        case Kind::Button: return button_key(static_cast<PadSlot>(static_cast<int>(v)));
    }
    return {};
}

void adjust_setting(Settings& s, SettingId id, int direction) {
    if (id >= SettingId::Count || direction == 0) return;
    const int d = direction < 0 ? -1 : 1;
    const Field& f = field(id);
    const double v = get_value(s, id);
    switch (f.kind) {
        case Kind::Choice: put_value(s, id, (static_cast<int>(v) + d + f.count) % f.count); return;
        case Kind::Bool: put_value(s, id, v != 0 ? 0 : 1); return;
        case Kind::Key:
        case Kind::Button: return;   // chosen by pressing it (bind_key, bind_button)
        case Kind::Spot: return;     // dragged (app/touch_editor.hpp)
        case Kind::Int:
            if (id == SettingId::FrameCap) {
                const int n = static_cast<int>(std::size(kCapStops));
                int i = 0;
                if (d > 0) {
                    while (i < n && kCapStops[i] <= v) ++i;
                    put_value(s, id, kCapStops[i < n ? i : 0]);
                } else {
                    i = n - 1;
                    while (i >= 0 && kCapStops[i] >= v) --i;
                    put_value(s, id, kCapStops[i >= 0 ? i : n - 1]);
                }
                return;
            }
            {
                const bool percent = id == SettingId::Volume || id == SettingId::MusicVolume || id == SettingId::EffectsVolume || id == SettingId::TouchOpacity;
                const double step = percent ? 10 : 1;
                double nv = v + d * step;
                if (percent && d > 0) nv = std::floor(v / step) * step + step;   // back on the grid
                if (nv > f.max) nv = f.min;
                if (nv < f.min) nv = f.max;
                put_value(s, id, nv);
            }
            return;
    }
}

void copy_setting(Settings& dst, const Settings& src, SettingId id) {
    if (id < SettingId::Count) put_value(dst, id, get_value(src, id));
}

bool same_setting(const Settings& a, const Settings& b, SettingId id) { return get_value(a, id) == get_value(b, id); }

// ---- JSON ---------------------------------------------------------------------------------------

namespace {

// A strict JSON reader with bounded depth. It validates everything (unknown compound values
// too, so junk cannot hide behind an unknown key) and reports the scalar of a value.
struct Json {
    enum class Type : u8 { None, String, Number, Bool, Null, Compound };
    std::string_view text;
    std::size_t pos = 0;
    bool bad = false;
    std::string why;

    void fail(const char* w) {
        if (!bad) why = w;
        bad = true;
    }
    void ws() {
        while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\n' || text[pos] == '\r')) ++pos;
    }
    bool take(char c) {
        ws();
        if (pos < text.size() && text[pos] == c) {
            ++pos;
            return true;
        }
        fail("unexpected character");
        return false;
    }
    static void utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }
    bool hex4(unsigned& v) {
        v = 0;
        for (int k = 0; k < 4; ++k) {
            if (pos >= text.size()) return false;
            const char c = text[pos++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned>(c - 'A' + 10);
            else return false;
        }
        return true;
    }
    void string(std::string* out) {
        if (!take('"')) return;
        for (;;) {
            if (pos >= text.size()) return fail("unterminated string");
            const auto c = static_cast<unsigned char>(text[pos++]);
            if (c == '"') return;
            if (c < 0x20) return fail("control character in a string");
            if (c != '\\') {
                if (out) *out += static_cast<char>(c);
                continue;
            }
            if (pos >= text.size()) return fail("unterminated string");
            const char e = text[pos++];
            char plain = 0;
            switch (e) {
                case '"': plain = '"'; break;
                case '\\': plain = '\\'; break;
                case '/': plain = '/'; break;
                case 'b': plain = '\b'; break;
                case 'f': plain = '\f'; break;
                case 'n': plain = '\n'; break;
                case 'r': plain = '\r'; break;
                case 't': plain = '\t'; break;
                case 'u': {
                    unsigned cp = 0;
                    if (!hex4(cp)) return fail("bad \\u escape");
                    if (cp >= 0xD800 && cp < 0xDC00) {
                        unsigned lo = 0;
                        if (pos + 1 < text.size() && text[pos] == '\\' && text[pos + 1] == 'u') {
                            pos += 2;
                            if (!hex4(lo) || lo < 0xDC00 || lo >= 0xE000) return fail("bad surrogate pair");
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        } else {
                            return fail("bad surrogate pair");
                        }
                    } else if (cp >= 0xDC00 && cp < 0xE000) {
                        return fail("bad surrogate pair");
                    }
                    if (out) utf8(*out, cp);
                    continue;
                }
                default: return fail("bad escape");
            }
            if (out) *out += plain;
        }
    }
    static bool digit(char c) { return c >= '0' && c <= '9'; }
    void number() {
        if (pos < text.size() && text[pos] == '-') ++pos;
        if (pos < text.size() && text[pos] == '0') ++pos;
        else if (pos < text.size() && text[pos] >= '1' && text[pos] <= '9') while (pos < text.size() && digit(text[pos])) ++pos;
        else return fail("bad number");
        if (pos < text.size() && text[pos] == '.') {
            ++pos;
            if (pos >= text.size() || !digit(text[pos])) return fail("bad number");
            while (pos < text.size() && digit(text[pos])) ++pos;
        }
        if (pos < text.size() && (text[pos] == 'e' || text[pos] == 'E')) {
            ++pos;
            if (pos < text.size() && (text[pos] == '+' || text[pos] == '-')) ++pos;
            if (pos >= text.size() || !digit(text[pos])) return fail("bad number");
            while (pos < text.size() && digit(text[pos])) ++pos;
        }
    }
    bool literal(std::string_view word) {
        if (text.substr(pos, word.size()) != word) return false;
        pos += word.size();
        return true;
    }
    // A value at nesting `depth` (the top-level object is depth 1). `scalar` gets a string's
    // decoded text, or a number's / literal's token.
    Type value(int depth, std::string* scalar) {
        ws();
        if (pos >= text.size()) {
            fail("unexpected end");
            return Type::None;
        }
        const char c = text[pos];
        if (c == '"') {
            string(scalar);
            return Type::String;
        }
        if (c == '{' || c == '[') {
            if (depth + 1 > kSettingsMaxDepth) {
                fail("nested too deep");
                return Type::None;
            }
            const char close = c == '{' ? '}' : ']';
            ++pos;
            ws();
            if (pos < text.size() && text[pos] == close) {
                ++pos;
                return Type::Compound;
            }
            for (;;) {
                if (close == '}') {
                    ws();
                    string(nullptr);
                    take(':');
                }
                value(depth + 1, nullptr);
                if (bad) return Type::None;
                ws();
                if (pos < text.size() && text[pos] == close) {
                    ++pos;
                    return Type::Compound;
                }
                if (!take(',')) return Type::None;
            }
        }
        const std::size_t begin = pos;
        Type t = Type::Number;
        if (c == '-' || digit(c)) number();
        else if (literal("true") || literal("false")) t = Type::Bool;
        else if (literal("null")) t = Type::Null;
        else fail("unexpected character");
        if (bad) return Type::None;
        if (scalar) *scalar = std::string(text.substr(begin, pos - begin));
        return t;
    }
};

}  // namespace

namespace {

// The defaults of 0.1.1 that have changed since.
constexpr std::pair<SettingId, const char*> kOldDefaults[] = {
    {SettingId::Backdrop, "black"},
    {SettingId::PixelAspect, "crt"},
    {SettingId::RunAhead, "false"},            // before 0.1.2 was released
    {SettingId::ResponsiveControls, "false"},   // the same
};

// Version 1 gave each button an action. What is not one of its defaults was chosen by the player.
struct OldButton {
    const char* key;
    PadSlot slot;
    std::string_view first;
};
constexpr OldButton kOldButtons[] = {
    {"pad_south", PadSlot::South, "jump"},          {"pad_east", PadSlot::East, "fire"},
    {"pad_west", PadSlot::West, "fire"},            {"pad_north", PadSlot::North, "look"},
    {"pad_back", PadSlot::Back, "escape"},          {"pad_start", PadSlot::Start, "pause"},
    {"pad_left_stick", PadSlot::LeftStick, "none"}, {"pad_right_stick", PadSlot::RightStick, "none"},
    {"pad_left_shoulder", PadSlot::LeftShoulder, "enter"}, {"pad_right_shoulder", PadSlot::RightShoulder, "look"},
    {"pad_left_trigger", PadSlot::LeftTrigger, "none"},    {"pad_right_trigger", PadSlot::RightTrigger, "fire"},
};
constexpr std::pair<std::string_view, Action> kOldActions[] = {
    {"jump", Action::Jump}, {"fire", Action::Strike}, {"enter", Action::Strike}, {"look", Action::Look}, {"pause", Action::Pause},
};

// Version 1 wrote every setting as soon as one was changed. A value that was the default then
// counts as never touched.
void read_version_1(SettingsDocument& doc, const Settings& defaults) {
    const auto forget = [&](SettingId id) {
        copy_setting(doc.values, defaults, id);
        doc.stored[static_cast<std::size_t>(id)] = false;
    };
    for (std::size_t i = 0; i < kSettingCount; ++i)
        if (const auto id = static_cast<SettingId>(i); same_setting(doc.values, defaults, id)) forget(id);
    for (const auto& [id, text] : kOldDefaults)
        if (setting_text(doc.values, id) == text) forget(id);
    bool buttons = false;
    for (const OldButton& b : kOldButtons) {
        const auto m = std::find_if(doc.unknown.begin(), doc.unknown.end(), [&](const UnknownMember& u) { return u.key == b.key; });
        if (m == doc.unknown.end()) continue;
        const std::string value = m->raw_value.size() >= 2 ? m->raw_value.substr(1, m->raw_value.size() - 2) : "";
        doc.unknown.erase(m);
        if (value == b.first) continue;
        for (const auto& [name, action] : kOldActions)
            if (value == name) buttons = bind_button(doc.values, action, 0, b.slot) || buttons;
    }
    for (std::size_t i = 0; buttons && i < kButtonActions * kBindings; ++i)
        doc.stored[static_cast<std::size_t>(SettingId::ButtonFirst) + i] = true;
}

}  // namespace

bool parse_settings(std::string_view json, const Settings& defaults, SettingsDocument& out, std::vector<std::string>& warnings) {
    out = SettingsDocument{};
    out.values = defaults;
    if (json.size() > kSettingsMaxBytes) {
        warnings.push_back("settings: the file is larger than 64 KiB; using defaults");
        out.keep_file = true;
        return false;
    }
    if (json.find('\0') != std::string_view::npos) {
        warnings.push_back("settings: the file contains a NUL byte; using defaults");
        out.keep_file = true;
        return false;
    }
    Json j;
    j.text = json;
    SettingsDocument doc;
    doc.values = defaults;
    std::vector<std::string> notes;
    double version = 1;
    if (j.take('{')) {
        j.ws();
        if (j.pos < json.size() && json[j.pos] == '}') {
            ++j.pos;
        } else {
            for (;;) {
                j.ws();
                const std::size_t key_begin = j.pos;
                std::string key;
                j.string(&key);
                const std::size_t key_end = j.pos;
                j.take(':');
                j.ws();
                const std::size_t value_begin = j.pos;
                std::string scalar;
                const Json::Type type = j.value(1, &scalar);
                if (j.bad) break;
                const std::size_t value_end = j.pos;
                SettingId id{};
                if (key == "version") {
                    double v = 0;
                    if (type != Json::Type::Number || !parse_number(scalar, v) || v != std::floor(v) || v < 1) {
                        notes.push_back("settings: invalid version; ignored");
                    } else if (v > kSettingsVersion) {
                        notes.push_back("settings: the file was written by a newer version; changes apply to this run only");
                        doc.keep_file = true;
                    }
                    if (type == Json::Type::Number && v >= 1) version = v;
                } else if (find_setting(key, id) && key == setting_key(id)) {
                    const Kind kind = field(id).kind;
                    const bool type_ok = kind == Kind::Choice || kind == Kind::Key || kind == Kind::Button || kind == Kind::Spot ? type == Json::Type::String
                                       : kind == Kind::Bool   ? type == Json::Type::Bool
                                                              : type == Json::Type::Number;
                    if (!type_ok || !set_setting(doc.values, id, scalar)) {
                        copy_setting(doc.values, defaults, id);
                        notes.push_back("settings: invalid value for " + key + "; using the default");
                    } else {
                        doc.stored[static_cast<std::size_t>(id)] = true;
                    }
                } else {
                    UnknownMember m{key, std::string(json.substr(key_begin, key_end - key_begin)),
                                    std::string(json.substr(value_begin, value_end - value_begin))};
                    const auto same = std::find_if(doc.unknown.begin(), doc.unknown.end(), [&](const UnknownMember& u) { return u.key == key; });
                    if (same != doc.unknown.end()) *same = std::move(m);
                    else doc.unknown.push_back(std::move(m));
                }
                j.ws();
                if (j.pos < json.size() && json[j.pos] == '}') {
                    ++j.pos;
                    break;
                }
                if (!j.take(',')) break;
            }
        }
        j.ws();
        if (!j.bad && j.pos != json.size()) j.fail("text after the object");
    }
    if (j.bad) {
        warnings.push_back("settings: malformed JSON (" + j.why + " at byte " + std::to_string(j.pos) + "); using defaults");
        out.keep_file = true;
        return false;
    }
    if (version < 2) read_version_1(doc, defaults);
    warnings.insert(warnings.end(), notes.begin(), notes.end());
    out = std::move(doc);
    return true;
}

std::string serialize_settings(const SettingsDocument& doc) {
    std::string s = "{\n  \"version\": " + std::to_string(kSettingsVersion);
    for (std::size_t i = 0; i < kSettingCount; ++i) {
        if (!doc.stored[i]) continue;
        const auto id = static_cast<SettingId>(i);
        const bool quote = kFields[i].kind != Kind::Bool && kFields[i].kind != Kind::Int;
        s += ",\n  \"";
        s += kFields[i].key;
        s += "\": ";
        if (quote) s += '"';
        s += setting_text(doc.values, id);
        if (quote) s += '"';
    }
    for (const UnknownMember& m : doc.unknown) s += ",\n  " + m.raw_key + ": " + m.raw_value;
    s += "\n}\n";
    return s;
}

LoadResult load_settings(const std::filesystem::path& path, const Settings& defaults, SettingsDocument& out,
                         std::vector<std::string>& warnings) {
    out = SettingsDocument{};
    out.values = defaults;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return ec ? LoadResult::Failed : LoadResult::Missing;
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        warnings.push_back("settings: cannot read the file; using defaults");
        out.keep_file = true;
        return LoadResult::Failed;
    }
    std::string text;
    char buf[4096];
    while (f.read(buf, sizeof buf) || f.gcount() > 0) {
        text.append(buf, static_cast<std::size_t>(f.gcount()));
        if (text.size() > kSettingsMaxBytes) break;
    }
    return parse_settings(text, defaults, out, warnings) ? LoadResult::Loaded : LoadResult::Failed;
}

bool save_settings(const std::filesystem::path& path, const SettingsDocument& doc, std::string& error) {
    std::filesystem::path tmp = path;
    tmp += ".tmp";
    const std::string text = serialize_settings(doc);
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) {
            error = "cannot create the settings file";
            return false;
        }
        f.write(text.data(), static_cast<std::streamsize>(text.size()));
        f.flush();
        if (!f) {
            error = "cannot write the settings file";
            f.close();
            std::error_code ec;
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }
    std::error_code ec;
    replace_file(tmp, path, ec);
    if (ec) {
        error = "cannot replace the settings file: " + ec.message();
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

// ---- the store ----------------------------------------------------------------------------------

SettingsStore::SettingsStore(std::filesystem::path path, const Settings& defaults)
    : path_(std::move(path)), defaults_(defaults), active_(defaults) {
    saved_.values = defaults;
}

void SettingsStore::load() {
    if (path_.empty()) {
        save_problem_ = "no user data folder: changes apply to this run only";
        warnings_.push_back("settings: " + save_problem_);
        return;
    }
    const LoadResult r = load_settings(path_, defaults_, saved_, warnings_);
    if (saved_.keep_file) {
        save_problem_ = r == LoadResult::Failed ? "settings file unreadable: not saved" : "settings file is newer: not saved";
    }
    active_ = saved_.values;
}

bool SettingsStore::override_setting(std::string_view key, std::string_view value, std::string& error) {
    SettingId id{};
    if (!find_setting(key, id)) {
        error = "unknown setting " + std::string(key);
        return false;
    }
    if (!set_setting(active_, id, value)) {
        error = "invalid value for " + std::string(key) + ": " + std::string(value);
        return false;
    }
    return true;
}

bool SettingsStore::commit(std::span<const SettingId> ids) {
    for (const SettingId id : ids) {
        copy_setting(saved_.values, active_, id);
        saved_.stored[static_cast<std::size_t>(id)] = true;
    }
    if (path_.empty() || saved_.keep_file) return false;
    std::string error;
    if (!save_settings(path_, saved_, error)) {
        save_problem_ = error;
        warnings_.push_back("settings: " + error);
        return false;
    }
    save_problem_.clear();
    return true;
}

}  // namespace pre2::app
