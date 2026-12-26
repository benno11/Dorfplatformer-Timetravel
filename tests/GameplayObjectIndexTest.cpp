#include "GameplayObjectIndex.h"
#include "LevelWrap.h"
#include "MovingPlatform.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>

int main() {
    // Includes mixed-order duplicate types and legacy/noncanonical launcher ID.
    std::vector<ObjectInstance> objects{
        {"1001", 16, 16, {}, 2}, {"96", 64, 64, {}, 1}, {"31", 64, 32, {}, 2},
        {"46", 100, 64, {}, 0}, {"62", 16, 16}, {"69", 16, 16},
        {"67", 200, 200}, {"95", 250, 250}, {"1104", 16, 16, 2},
        {"1002", 16, 16}, {"046", 120, 120}, {"1104", 16, 16, 3}
    };
    std::vector<int> ids{1001,96,31,46,62,69,67,95,1104,1002,46,1104};
    GameplayObjectIndex index;
    index.rebuild(objects, ids);
    assert((index.contacts == std::vector<int>{0,7,9}));
    assert((index.launchers == std::vector<int>{2,3}));
    assert((index.platforms == std::vector<int>{1}));
    assert((index.parameters == std::vector<int>{8,11}));
    assert((index.signs == std::vector<int>{6}));
    assert(index.renderOrder == EditorObjects::renderOrder(objects));
    Player p; p.x = p.y = 0; p.w = p.h = 32;
    assert(!UpdateIndexedLevelWrapTriggerState(p, objects, index.wrapXOn, index.wrapXOff, true));
    TileMap map; map.resize(16, 16);
    LevelMeta meta; std::vector<bool> contacts;
    auto triggered = LevelParameters::updateIndexed(p, map, objects, index.parameters, contacts, meta, false, false);
    assert((triggered == std::vector<int>{1104,1104}) && meta.world == 3);
    assert(LevelParameters::updateIndexed(p, map, objects, index.parameters, contacts, meta, false, false).empty());
    // Simultaneous removals are stable across vector<bool>, positions, layer and
    // parallel runtime state. A removed index is invalid; later ones shift.
    const std::vector<int> removed{0,7};
    ObjectRemoval::compact(objects, removed);
    ObjectRemoval::compact(ids, removed);
    ObjectRemoval::compact(contacts, removed);
    assert(objects.size() == 10 && ids.size() == 10 && contacts.size() == 10);
    assert(ObjectRemoval::remap(0, removed) == -1 && ObjectRemoval::remap(6, removed) == 5);
    assert(ObjectRemoval::remap(7, removed) == -1 && ObjectRemoval::remap(11, removed) == 9);
    index.rebuild(objects, ids);
    assert((index.contacts == std::vector<int>{7}));
    assert((index.platforms == std::vector<int>{0}));
    assert((index.parameters == std::vector<int>{6,9}));
    assert(contacts[6] && contacts[9]);
    assert(index.renderOrder == EditorObjects::renderOrder(objects));
    std::vector<int> shortVector{1,2};
    ObjectRemoval::compact(shortVector, removed);
    assert((shortVector == std::vector<int>{2}));
    // Indexed moving platforms preserve support and elapsed time and avoid
    // any rider search for inactive/finished groups.
    std::vector<MovingPlatform::State> states(objects.size());
    std::vector<SDL_FPoint> deltas;
    std::vector<bool> carried;
    MovingPlatform::advanceObjectsIndexed(objects, states, ids, index.platforms, deltas, carried, 1, 32);
    assert(deltas.size() == objects.size() && carried.empty());
    const auto original = objects;
    MovingPlatform::synchronizeIndexed(states, index.platforms, true);
    MovingPlatform::advanceObjectsIndexed(objects, states, ids, index.platforms, deltas, carried, 1, 32);
    assert(deltas[0].x < 0 && deltas[1].x == deltas[0].x);
    assert(objects[0].x == original[0].x + deltas[0].x);
    assert(objects[1].x == original[1].x + deltas[1].x);
    assert(index.renderOrder == EditorObjects::renderOrder(objects));
}
