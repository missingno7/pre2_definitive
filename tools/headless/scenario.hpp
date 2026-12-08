// Scenario files (verification/README.md "Scenario files"; port of verification/ref_scenario.c).
#pragma once

#include <array>
#include <string>
#include <vector>

#include "core/int.hpp"

namespace pre2::headless {

enum class StartKind { New, Code, Poke, Demo, Keys };

struct Hold {
    int seg = -1;                // -1 = every segment
    int from = 0, to = -1;       // inclusive; to < 0 = open
    int period = 0, on_from = 0, on_to = 0;
    std::vector<u8> codes;
};

struct Poke {
    int seg = 0;
    int tick = 0;
    std::string label;
    u32 value = 0;
    int width = 0;               // 0 = the label's declared width
};

// A key event at a logical time (start keys: the front end and the screens by script).
struct TimedKey {
    i64 at_ms = 0;
    u8 code = 0;                 // make code
    bool down = true;
};

struct Scenario {
    std::string name = "unnamed";
    StartKind start = StartKind::New;
    int level = 0;
    int expert = 0;
    int year = 1995, month = 6, day = 1;
    int max_ticks = 0;
    int max_segments = 0;
    bool stop_at_frontend = true;
    double max_seconds = 900;
    u32 pause_ms = 500;
    std::vector<Hold> holds;
    std::vector<Poke> pokes;
    std::vector<TimedKey> timed;
    bool timing_fast = false;
};

// Throws std::runtime_error with "path:line: message".
Scenario load_scenario(const std::string& path);
// Whether the tick-begin schedule releases `code` when held and not scheduled: every code, except
// in start keys, where only the codes its hold rules name (ref_scenario.c ref_scenario_manages).
bool scenario_manages(const Scenario& s, int code);
// The scan codes held at `tick` of segment `seg` (out[code] = 1).
std::array<u8, 128> scenario_keys(const Scenario& s, int seg, int tick);

}  // namespace pre2::headless
