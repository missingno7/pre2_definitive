#pragma once
#include "game/scene_screens.hpp"
#include "game/tables/frontend.hpp"

namespace pre2 {
constexpr unsigned caption_glyph(char c) { return c <= '9' ? c - '0' : c - 'A' + 10; }
constexpr std::uint64_t caption_key(unsigned glyph) { return (std::uint64_t{8} << 32) | glyph; }

template<class Draw>
void scroll_captions(const ScrollView& view, const Draw& draw) {
    if (!view.caption_visible) return;
    if (view.screen == ScrollScreen::ModeSelect) {
        draw(tables::kTextMode, 96, 80, 32, "mode-label");
        draw(view.caption_expert ? tables::kTextExpert : tables::kTextBeginner, 64, 114, 24, "difficulty");
    } else if (view.screen == ScrollScreen::CodeEntry) {
        draw(tables::kTextEnterCode, 40, 72, 24, "code-label");
        const char* boxes = reinterpret_cast<const char*>(view.caption_boxes.data());
        draw(std::string_view(boxes, view.caption_boxes.size()), 104, 122, 32, "code-entry");
    }
}
}
