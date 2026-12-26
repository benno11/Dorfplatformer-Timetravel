#pragma once
#include "UiScale.h"
#include <string_view>

namespace FpsCounter {
enum class Mode { Both, Render, Update };
inline constexpr Mode defaultMode = Mode::Both;
inline Mode decode(std::string_view value) {
    return value == "render" ? Mode::Render : value == "update" ? Mode::Update : defaultMode;
}
inline const char* encode(Mode value) {
    return value == Mode::Render ? "render" : value == Mode::Update ? "update" : "both";
}
inline const char* label(Mode value) {
    return value == Mode::Render ? "Render FPS" : value == Mode::Update ? "Update FPS" : "Update + Render";
}
inline Mode next(Mode value) {
    return value == Mode::Both ? Mode::Render : value == Mode::Render ? Mode::Update : Mode::Both;
}
inline int rows(Mode mode, bool gameplay) { return gameplay && mode == Mode::Both ? 2 : 1; }

struct Layout {
    SDL_Rect panel{};
    int pad = 0, rowHeight = 0;
    float scale = 1.f;
};
// The caller reserves space for the title logo, pause control or other
// overlays. Fit both rows into that space instead of placing them off-screen.
inline Layout layout(SDL_Rect available, float requestedScale, int menuPadding, int rowCount) {
    rowCount = std::clamp(rowCount, 1, 2);
    if (available.w < 18 || available.h < rowCount * 8 + 4) return {};
    const int authoredPad = 8 + UiScale::clampMenuPadding(menuPadding) / 4;
    const float scale = std::min({std::max(.01f, requestedScale),
        available.w / float(230 + 2 * authoredPad),
        available.h / float(rowCount * 38 + 2 * authoredPad)});
    const int width = std::min(available.w, std::max(18, int(std::lround((230 + 2 * authoredPad) * scale))));
    const int pad = std::clamp(int(std::lround(authoredPad * scale)), 1,
        std::max(1, std::min(width / 4, (available.h - rowCount) / 2)));
    const int row = std::clamp(int(std::lround(38 * scale)), 1,
        std::max(1, (available.h - 2 * pad) / rowCount));
    return {{available.x + available.w - width, available.y, width, rowCount * row + 2 * pad}, pad, row, scale};
}
}
