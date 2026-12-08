// Scenario files (verification/README.md "Scenario files"; port of verification/ref_scenario.c).
#pragma once

#include <array>
#include <string>
#include <vector>

#include "core/int.hpp"

namespace pre2::headless {

enum class StartKind { New, Code, Poke, Demo };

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
};

// Throws std::runtime_error with "path:line: message".
Scenario load_scenario(const std::string& path);
// The scan codes held at `tick` of segment `seg` (out[code] = 1).
std::array<u8, 128> scenario_keys(const Scenario& s, int seg, int tick);

}  // namespace pre2::headless
