#pragma once
#include "EditorObjectTools.h"
#include "LevelParameterObjects.h"
#include "ObjectIds.h"
#include <utility>

// Objects retain their original ordering (including overlapping triggers).
// Refresh only when the object list, IDs or layers change, never for movement.
struct GameplayObjectIndex {
    std::vector<int> platforms, springs, bumpers, launchers, signs, fastTravel;
    std::vector<int> water, contacts, parameters, wrapXOn, wrapXOff, wrapYOn, wrapYOff;
    std::vector<int> renderOrder;

    void rebuild(const std::vector<ObjectInstance>& objects, const std::vector<int>& ids) {
        for (auto* list : {&platforms, &springs, &bumpers, &launchers, &signs, &fastTravel,
                          &water, &contacts, &parameters, &wrapXOn, &wrapXOff, &wrapYOn, &wrapYOff})
            list->clear();
        const auto count = std::min(objects.size(), ids.size());
        for (size_t i = 0; i < count; ++i) {
            const int index = static_cast<int>(i), id = ids[i];
            if (id == ObjectIds::MovingPlatform) platforms.push_back(index);
            if (objects[i].id == "31") { springs.push_back(index); launchers.push_back(index); }
            if (objects[i].id == "46") { bumpers.push_back(index); launchers.push_back(index); }
            if (id == 67) signs.push_back(index);
            if (id >= 57 && id <= 61) fastTravel.push_back(index);
            if (id == ObjectIds::ShellChraker || id == ObjectIds::Pickup || id == ObjectIds::Goal)
                contacts.push_back(index);
            if (LevelParameters::valid(objects[i])) parameters.push_back(index);
            if (id == 62) wrapXOn.push_back(index);
            if (id == 69) wrapXOff.push_back(index);
            if (id == 63) wrapYOn.push_back(index);
            if (id == 70) wrapYOff.push_back(index);
            if (id >= 0 && !(id >= 57 && id <= 63) && id != 69 && id != 70 &&
                id != ObjectIds::CameraExclusion && id != ObjectIds::DiagonalCameraExclusion &&
                id != ObjectIds::BossCameraOverride &&
                !LevelParameters::definition(id)) water.push_back(index);
        }
        EditorObjects::renderOrder(objects, renderOrder);
    }
};

// A contact pass records removals in ascending original-index order. Compact
// each parallel state array once rather than shifting it for every pickup.
namespace ObjectRemoval {
template <class T>
void compact(std::vector<T>& values, const std::vector<int>& removed) {
    if (removed.empty()) return;
    size_t read = std::min(values.size(), static_cast<size_t>(removed.front()));
    size_t write = read, next = 0;
    for (; read < values.size(); ++read) {
        if (next < removed.size() && read == static_cast<size_t>(removed[next])) { ++next; continue; }
        if (write != read) values[write] = std::move(values[read]);
        ++write;
    }
    values.resize(write);
}
inline int remap(int index, const std::vector<int>& removed) {
    if (index < 0) return index;
    const auto it = std::lower_bound(removed.begin(), removed.end(), index);
    if (it != removed.end() && *it == index) return -1;
    return index - static_cast<int>(it - removed.begin());
}
}
