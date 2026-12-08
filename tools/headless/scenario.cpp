#include "scenario.hpp"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace pre2::headless {

namespace {

struct KeyName {
    const char* name;
    u8 code;
};
constexpr KeyName kKeys[] = {
    {"left", 0x4B}, {"right", 0x4D}, {"up", 0x48},    {"down", 0x50},  {"fire", 0x39}, {"space", 0x39},
    {"enter", 0x1C}, {"look", 0x4C}, {"pause", 0x19}, {"p", 0x19},     {"f1", 0x3B},   {"f2", 0x3C},
    {"f3", 0x3D},   {"f4", 0x3E},    {"ctrl", 0x1D},  {"alt", 0x38},   {"w", 0x11},    {"e", 0x12},
};

int key_code(const std::string& name) {
    for (const KeyName& k : kKeys)
        if (name == k.name) return k.code;
    if (name.rfind("sc:", 0) == 0) {
        char* end = nullptr;
        const long v = std::strtol(name.c_str() + 3, &end, 16);
        if (*end == 0 && v > 1 && v < 0x80) return static_cast<int>(v);
    }
    return -1;
}

bool parse_range(const std::string& s, Hold& h) {
    std::string b = s;
    const auto slash = b.find('/');
    if (slash != std::string::npos) {
        const std::string p = b.substr(slash + 1);
        b = b.substr(0, slash);
        if (std::sscanf(p.c_str(), "%d:%d-%d", &h.period, &h.on_from, &h.on_to) != 3 || h.period <= 0) return false;
    }
    if (b == "*") {
        h.from = 0;
        h.to = -1;
        return true;
    }
    const auto dash = b.find('-');
    if (dash == std::string::npos) {
        h.from = h.to = std::atoi(b.c_str());
        return true;
    }
    h.from = std::atoi(b.substr(0, dash).c_str());
    h.to = dash + 1 < b.size() ? std::atoi(b.substr(dash + 1).c_str()) : -1;
    return true;
}

}  // namespace

Scenario load_scenario(const std::string& path) {
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot open scenario " + path);
    Scenario s;
    std::string line;
    int ln = 0;
    auto fail = [&](const char* msg) { throw std::runtime_error(path + ":" + std::to_string(ln) + ": " + msg); };
    while (std::getline(f, line)) {
        ++ln;
        if (const auto h = line.find('#'); h != std::string::npos) line.resize(h);
        std::istringstream in(line);
        std::vector<std::string> tok;
        for (std::string t; in >> t;) tok.push_back(t);
        if (tok.empty()) continue;
        const std::size_t n = tok.size();
        if (tok[0] == "name" && n == 2) {
            s.name = tok[1];
        } else if (tok[0] == "start" && n >= 2) {
            std::size_t want = 0;
            if (tok[1] == "new") { s.start = StartKind::New; want = 3; }
            else if (tok[1] == "code") { s.start = StartKind::Code; want = 4; }
            else if (tok[1] == "poke") { s.start = StartKind::Poke; want = 4; }
            else if (tok[1] == "demo") { s.start = StartKind::Demo; want = 2; }
            else if (tok[1] == "keys") { s.start = StartKind::Keys; want = 2; }
            else fail("start new|code|poke|demo|keys");
            if (n != want) fail("wrong number of start arguments");
            if (want == 4) s.level = static_cast<int>(std::strtol(tok[2].c_str(), nullptr, 0));
            if (want >= 3) {
                if (tok[n - 1] == "expert") s.expert = 1;
                else if (tok[n - 1] == "beginner") s.expert = 0;
                else fail("mode must be beginner or expert");
            }
        } else if (tok[0] == "date" && n == 4) {
            s.year = std::atoi(tok[1].c_str());
            s.month = std::atoi(tok[2].c_str());
            s.day = std::atoi(tok[3].c_str());
        } else if (tok[0] == "max-ticks" && n == 2) {
            s.max_ticks = std::atoi(tok[1].c_str());
        } else if (tok[0] == "max-segments" && n == 2) {
            s.max_segments = std::atoi(tok[1].c_str());
        } else if (tok[0] == "max-seconds" && n == 2) {
            s.max_seconds = std::atof(tok[1].c_str());
        } else if (tok[0] == "pause-ms" && n == 2) {
            s.pause_ms = static_cast<u32>(std::atoi(tok[1].c_str()));
        } else if (tok[0] == "stop-at-frontend" && n == 2) {
            s.stop_at_frontend = tok[1] == "yes";
        } else if (tok[0] == "timing" && n == 2) {
            s.timing_fast = tok[1] == "fast";    // the tracer's clock option; the native clock is that one
        } else if (tok[0] == "key" && (n == 3 || n == 4)) {
            // key MS NAME [tap|down|up]: tap = make at MS, break 100 ms later
            const int c = key_code(tok[2]);
            if (c < 0) fail("unknown key");
            const std::string how = n == 4 ? tok[3] : "tap";
            if (how != "tap" && how != "down" && how != "up") fail("key MS NAME [tap|down|up]");
            const i64 at = std::atoll(tok[1].c_str());
            if (how != "up") s.timed.push_back({at, static_cast<u8>(c), true});
            if (how != "down") s.timed.push_back({how == "tap" ? at + 100 : at, static_cast<u8>(c), false});
        } else if (tok[0] == "hold" && n >= 4) {
            Hold h;
            h.seg = tok[1] == "*" ? -1 : std::atoi(tok[1].c_str());
            if (!parse_range(tok[2], h)) fail("bad tick range");
            for (std::size_t i = 3; i < n && h.codes.size() < 16; ++i) {
                const int c = key_code(tok[i]);
                if (c < 0) fail("unknown key");
                h.codes.push_back(static_cast<u8>(c));
            }
            s.holds.push_back(std::move(h));
        } else if (tok[0] == "poke" && n >= 4) {
            for (std::size_t i = 3; i < n; ++i) {
                Poke p;
                p.seg = std::atoi(tok[1].c_str());
                p.tick = std::atoi(tok[2].c_str());
                std::string t = tok[i];
                const auto eq = t.find('=');
                if (eq == std::string::npos) fail("poke Label=value");
                p.value = static_cast<u32>(std::strtoul(t.c_str() + eq + 1, nullptr, 16));
                t.resize(eq);
                if (const auto colon = t.find(':'); colon != std::string::npos) {
                    const char w = colon + 1 < t.size() ? t[colon + 1] : '?';
                    p.width = w == 'b' ? 1 : w == 'w' ? 2 : w == 'd' ? 4 : -1;
                    if (p.width < 0) fail("width suffix :b, :w or :d");
                    t.resize(colon);
                }
                p.label = t;
                s.pokes.push_back(std::move(p));
            }
        } else {
            fail("unknown directive");
        }
    }
    return s;
}

bool scenario_manages(const Scenario& s, int code) {
    if (s.start != StartKind::Keys) return true;
    for (const Hold& h : s.holds)
        for (u8 c : h.codes)
            if (c == code) return true;
    return false;
}

std::array<u8, 128> scenario_keys(const Scenario& s, int seg, int tick) {
    std::array<u8, 128> out{};
    for (const Hold& h : s.holds) {
        if (h.seg != -1 && h.seg != seg) continue;
        if (tick < h.from || (h.to >= 0 && tick > h.to)) continue;
        if (h.period) {
            const int ph = tick % h.period;
            if (ph < h.on_from || ph > h.on_to) continue;
        }
        for (u8 c : h.codes) out[c] = 1;
    }
    return out;
}

}  // namespace pre2::headless
