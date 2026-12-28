#pragma once
#include <algorithm>
#include <array>
#include <numeric>
#include <cmath>
#include <set>
#include <tuple>
#include "LevelLoader.h"

namespace EditorObjects {
inline constexpr int maxLayer = 9;
inline bool at(const ObjectInstance& object, int x, int y, int layer) {
    return object.layer == layer && (int)std::floor(object.x / 32.0f) == x && (int)std::floor(object.y / 32.0f) == y;
}
inline int find(const std::vector<ObjectInstance>& objects, int x, int y, int layer) {
    for (int i = (int)objects.size() - 1; i >= 0; --i) if (at(objects[i], x, y, layer)) return i;
    return -1;
}
// Find the next occupied layer below the current one, wrapping to the top.
// Used to pick stacked objects without exposing a permanent layer selector.
inline int findNextLayer(const std::vector<ObjectInstance>& objects, int x, int y, int currentLayer) {
    int below = -1, highest = -1;
    for (size_t i = 0; i < objects.size(); ++i) {
        const auto& obj = objects[i];
        if (obj.layer == currentLayer || obj.layer < 0 || obj.layer > maxLayer || !at(obj, x, y, obj.layer)) continue;
        if (highest < 0 || obj.layer >= objects[highest].layer) highest = static_cast<int>(i);
        if (obj.layer < currentLayer && (below < 0 || obj.layer >= objects[below].layer)) below = static_cast<int>(i);
    }
    return below >= 0 ? below : highest;
}
inline bool erase(std::vector<ObjectInstance>& objects, int x, int y, int layer, bool deleteActive) {
    if (!deleteActive) return false;
    const size_t before = objects.size();
    objects.erase(std::remove_if(objects.begin(), objects.end(), [&](const auto& obj) { return at(obj, x, y, layer); }), objects.end());
    return before != objects.size();
}
inline void replace(std::vector<ObjectInstance>& objects, const ObjectInstance& object) {
    const int x = (int)std::floor(object.x / 32.0f), y = (int)std::floor(object.y / 32.0f);
    const int index = find(objects, x, y, object.layer);
    if (index >= 0) objects[index] = object;
    else objects.push_back(object);
}

using Selection = std::vector<int>; // sorted, unique object indices
inline bool selected(const Selection& selection, int index) {
    return std::binary_search(selection.begin(), selection.end(), index);
}
inline void toggle(Selection& selection, int index) {
    if (index < 0) return;
    auto it = std::lower_bound(selection.begin(), selection.end(), index);
    if (it != selection.end() && *it == index) selection.erase(it);
    else selection.insert(it, index);
}
inline void selectRect(const std::vector<ObjectInstance>& objects, Selection& selection,
                       int x1, int y1, int x2, int y2, int layer, bool additive) {
    if (x1 > x2) std::swap(x1, x2);
    if (y1 > y2) std::swap(y1, y2);
    Selection result;
    for (size_t i = 0; i < objects.size(); ++i) {
        const auto& obj = objects[i];
        const float x = std::floor(obj.x / 32.0f), y = std::floor(obj.y / 32.0f);
        if ((additive && selected(selection, static_cast<int>(i))) ||
            (obj.layer == layer && x >= x1 && x <= x2 && y >= y1 && y <= y2))
            result.push_back(static_cast<int>(i));
    }
    selection.swap(result);
}
// Validate every destination before changing anything. Move and layer changes
// never overwrite other objects, including objects on inactive layers.
inline bool transform(std::vector<ObjectInstance>& objects, const Selection& selection,
                      int dx, int dy, int width, int height,
                      std::optional<int> layer = {}, std::optional<int> parameter = {}) {
    if (selection.empty() || selection.front() < 0 ||
        static_cast<size_t>(selection.back()) >= objects.size() ||
        (layer && (*layer < 0 || *layer > maxLayer))) return false;
    using Cell = std::tuple<int, int, int>;
    std::set<Cell> occupied;
    auto inside = [&](double x, double y) {
        return x >= 0 && y >= 0 && x < double(width) * 32 && y < double(height) * 32;
    };
    auto key = [](int l, double x, double y) -> Cell {
        return {l, static_cast<int>(x / 32), static_cast<int>(y / 32)};
    };
    const bool relocate = dx || dy || layer.has_value();
    if (relocate) {
        for (size_t i = 0; i < objects.size(); ++i) {
            const auto& obj = objects[i];
            if (!selected(selection, static_cast<int>(i)) && inside(obj.x, obj.y))
                occupied.insert(key(obj.layer, obj.x, obj.y));
        }
    }
    for (int i : selection) {
        const auto& obj = objects[i];
        const double x = obj.x + 32.0 * dx, y = obj.y + 32.0 * dy;
        if (!inside(x, y)) return false;
        if (relocate && !occupied.insert(key(layer.value_or(obj.layer), x, y)).second) return false;
    }
    for (int i : selection) {
        auto& obj = objects[i];
        obj.x += 32.0f * dx;
        obj.y += 32.0f * dy;
        if (layer) obj.layer = *layer;
        if (parameter) obj.parameterValue = *parameter;
    }
    return true;
}
inline void eraseSelected(std::vector<ObjectInstance>& objects, Selection& selection) {
    size_t index = 0;
    objects.erase(std::remove_if(objects.begin(), objects.end(), [&](const auto&) {
        return selected(selection, static_cast<int>(index++));
    }), objects.end());
    selection.clear();
}
inline void renderOrder(const std::vector<ObjectInstance>& objects, std::vector<int>& indices) {
    indices.resize(objects.size());
    std::array<size_t, maxLayer + 1> next{};
    for (const auto& object : objects) {
        if (object.layer < 0 || object.layer > maxLayer) {
            // Preserve ordering for legacy or mod-supplied layers outside 0-9.
            std::iota(indices.begin(), indices.end(), 0);
            std::stable_sort(indices.begin(), indices.end(), [&](int a, int b) {
                return objects[a].layer < objects[b].layer;
            });
            return;
        }
        ++next[object.layer];
    }
    size_t offset = 0;
    for (auto& count : next) {
        const size_t size = count;
        count = offset;
        offset += size;
    }
    for (size_t i = 0; i < objects.size(); ++i)
        indices[next[objects[i].layer]++] = static_cast<int>(i);
}
inline std::vector<int> renderOrder(const std::vector<ObjectInstance>& objects) {
    std::vector<int> indices;
    renderOrder(objects, indices);
    return indices;
}
}
