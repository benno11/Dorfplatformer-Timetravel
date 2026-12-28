#pragma once
#include <SDL3/SDL_rect.h>
#include <algorithm>
#include <cmath>

namespace EditorSidebar {
enum class Tab { Tiles, Objects, View };
inline constexpr bool canEdit(Tab tab) { return tab != Tab::View; }
inline constexpr bool objectTools(Tab tab) { return tab == Tab::Objects; }
inline constexpr bool layerTools(Tab tab, bool hasSelection) { return objectTools(tab) && hasSelection; }
inline constexpr Tab next(Tab tab) {
    return tab == Tab::Tiles ? Tab::Objects : tab == Tab::Objects ? Tab::View : Tab::Tiles;
}

struct Layout {
    SDL_Rect tileTab{}, objectTab{}, viewTab{};
    SDL_Rect select{}, move{}, erase{}, configObject{}, layerDown{}, layerValue{}, layerUp{};
    SDL_Rect zoomOut{}, zoomValue{}, zoomIn{}, brushDown{}, brushValue{}, brushUp{}, levelConfig{};
    SDL_Rect palette{}, footer{};
    int rowHeight = 1, rows = 0, gap = 1, rowGap = 1, scrollbarWidth = 1;
    SDL_Rect row(int index) const {
        return {palette.x, palette.y + index * rowHeight, std::max(0, palette.w - scrollbarWidth - gap), std::max(1, rowHeight - rowGap)};
    }
};

inline Layout make(Tab tab, bool hasSelection, int x, int y, int width, int height, float scale) {
    Layout out;
    auto u = [&](int n) { return std::max(1, int(std::lround(n * scale))); };
    width = std::max(1, width);
    height = std::max(1, height);
    const int gap = out.gap = std::min(u(6), std::max(1, width / 12));
    const int tabH = u(40), toolH = u(34), footerH = u(56);
    out.rowHeight = u(42);
    out.rowGap = u(4);
    out.scrollbarWidth = u(8);
    auto slot = [&](int top, int h, int index, int count) {
        const int space = std::max(0, width - gap * (count - 1));
        const int left = space * index / count;
        const int right = space * (index + 1) / count;
        return SDL_Rect{x + left + gap * index, top, right - left, h};
    };
    out.tileTab = slot(y, tabH, 0, 3);
    out.objectTab = slot(y, tabH, 1, 3);
    out.viewTab = slot(y, tabH, 2, 3);
    const int top = y + tabH + gap;
    out.footer = {x, std::max(top, y + height - footerH), width, footerH};
    if (tab == Tab::View) {
        auto stepper = [&](int at, SDL_Rect& down, SDL_Rect& value, SDL_Rect& up) {
            const int button = std::max(1, std::min(toolH, width / 4));
            down = {x, at, button, toolH};
            up = {x + width - button, at, button, toolH};
            value = {x + button + gap, at, std::max(0, width - 2 * (button + gap)), toolH};
        };
        stepper(top, out.zoomOut, out.zoomValue, out.zoomIn);
        stepper(top + toolH + gap, out.brushDown, out.brushValue, out.brushUp);
        out.levelConfig = {x, top + 2 * (toolH + gap), width, toolH};
        return out;
    }
    const int toolsY = std::max(top, out.footer.y - u(12) - toolH);
    if (objectTools(tab)) {
        out.select = slot(toolsY, toolH, 0, 3);
        out.move = slot(toolsY, toolH, 1, 3);
        out.erase = slot(toolsY, toolH, 2, 3);
    } else {
        out.erase = {x, toolsY, width, toolH};
    }
    int paletteBottom = toolsY - gap;
    if (layerTools(tab, hasSelection)) {
        const int contextY = toolsY - toolH - gap;
        out.configObject = slot(contextY, toolH, 0, 2);
        const SDL_Rect layer = slot(contextY, toolH, 1, 2);
        const int stepW = std::max(1, std::min(toolH, layer.w / 4));
        out.layerDown = {layer.x, layer.y, stepW, layer.h};
        out.layerUp = {layer.x + layer.w - stepW, layer.y, stepW, layer.h};
        out.layerValue = {layer.x + stepW, layer.y, std::max(0, layer.w - 2 * stepW), layer.h};
        paletteBottom = contextY - gap;
    }
    out.rows = std::max(0, (paletteBottom - top) / out.rowHeight);
    out.palette = {x, top, width, out.rows * out.rowHeight};
    return out;
}

inline int maxScroll(int count, int rows) { return std::max(0, count - std::max(1, rows)); }
inline SDL_Rect scrollThumb(SDL_Rect track, int count, int rows, int scroll, int minimumHeight) {
    const int maximum = maxScroll(count, rows);
    const int height = std::min(track.h, std::max(minimumHeight, track.h * rows / std::max(1, count)));
    return {track.x, track.y + (track.h - height) * std::clamp(scroll, 0, maximum) / std::max(1, maximum), track.w, height};
}
inline int scrollAt(SDL_Rect track, int thumbHeight, int count, int rows, int thumbTop) {
    const int maximum = maxScroll(count, rows);
    const int travel = track.h - thumbHeight;
    if (travel <= 0) return 0;
    return std::clamp(int(std::lround(double(thumbTop - track.y) * maximum / travel)), 0, maximum);
}
inline int scrollToItem(int scroll, int item, int count, int rows) {
    if (rows <= 0) return 0;
    if (item < scroll) scroll = item;
    if (item >= scroll + rows) scroll = item - rows + 1;
    return std::clamp(scroll, 0, maxScroll(count, rows));
}
}
