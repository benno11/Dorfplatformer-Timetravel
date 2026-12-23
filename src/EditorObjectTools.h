#pragma once
#include <algorithm>
#include <array>
#include <numeric>
#include <cmath>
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
