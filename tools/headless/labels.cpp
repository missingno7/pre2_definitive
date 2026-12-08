#include "labels.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

namespace pre2::headless {

namespace {

const Label kTable[] = {
#include "labels_table.inc"
};

std::vector<Label> sorted() {
    std::vector<Label> v(std::begin(kTable), std::end(kTable));
    std::sort(v.begin(), v.end(), [](const Label& a, const Label& b) {
        if (a.off != b.off) return a.off < b.off;
        return std::strcmp(a.name, b.name) < 0;
    });
    return v;
}

}  // namespace

const std::vector<Label>& labels_by_offset() {
    static const std::vector<Label> v = sorted();
    return v;
}

const Label* find_label(std::string_view name) {
    for (const Label& l : labels_by_offset())
        if (name == l.name) return &l;
    return nullptr;
}

u16 label_off(std::string_view name) {
    const Label* l = find_label(name);
    if (!l) throw std::runtime_error("DATA label " + std::string(name) + " not in the label table");
    return l->off;
}

}  // namespace pre2::headless
