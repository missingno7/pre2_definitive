// The reconstruction's DATA labels (name, DS offset, declared width): the names the trace uses
// (verification/TRACE.md). Generated table: labels_table.inc (gen_labels.py).
#pragma once

#include <string_view>
#include <vector>

#include "core/int.hpp"

namespace pre2::headless {

struct Label {
    const char* name;
    u16 off;
    u8 width;   // 1, 2, 4; 0 = no declaration found
};

// Sorted by offset, then name (the reference's order).
const std::vector<Label>& labels_by_offset();
const Label* find_label(std::string_view name);
// Offset of a label that must exist (throws std::runtime_error otherwise).
u16 label_off(std::string_view name);

}  // namespace pre2::headless
