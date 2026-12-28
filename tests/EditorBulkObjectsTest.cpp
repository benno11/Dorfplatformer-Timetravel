#include "EditorObjectTools.h"
#include "BossCameraOverride.h"
#include "GameplayObjectIndex.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>

int main() {
    using namespace EditorObjects;
    std::vector<ObjectInstance> objects{
        {"1104", 17, 18, 2, 0}, {"1104", 49, 18, 3, 0},
        {"95", 81, 18, {}, 0}, {"96", 49, 18, {}, 1},
        {"1003", 17, 114, {}, 0}
    };
    // Stacked objects remain reachable without a permanently visible layer picker.
    assert(findNextLayer(objects, 1, 0, 0) == 3);
    assert(findNextLayer(objects, 1, 0, 1) == 1);
    assert(findNextLayer(objects, 0, 0, 0) == -1);
    Selection selection;
    selectRect(objects, selection, 1, 0, 0, 0, 0, false);
    assert((selection == Selection{0, 1}));
    toggle(selection, 0);
    assert((selection == Selection{1}));
    toggle(selection, 0);
    selectRect(objects, selection, 0, 3, 0, 3, 0, true);
    assert((selection == Selection{0, 1, 4}));
    toggle(selection, 4);
    // Collision with unselected object or boundary leaves the entire selection unchanged.
    assert(!transform(objects, selection, 1, 0, 6, 6));
    assert(!transform(objects, selection, -1, 0, 6, 6));
    assert(objects[0].x == 17 && objects[1].x == 49);
    assert(!transform(objects, selection, 0, 0, 6, 6, 1, 4));
    assert(objects[0].layer == 0 && objects[0].parameterValue == 2);
    // Movement preserves sub-tile offsets, object type, order and properties.
    assert(transform(objects, selection, 0, 1, 6, 6));
    assert(objects[0].x == 17 && objects[0].y == 50 && objects[1].y == 50);
    assert(objects[0].parameterValue == 2 && objects[1].parameterValue == 3);
    assert(transform(objects, selection, 0, 0, 6, 6, 1, 4));
    assert(objects[0].layer == 1 && objects[1].layer == 1);
    assert(objects[0].parameterValue == 4 && objects[1].parameterValue == 4);
    eraseSelected(objects, selection);
    assert(selection.empty() && objects.size() == 3);
    assert(objects[0].id == "95" && objects[1].id == "96" && objects[2].id == "1003");
    GameplayObjectIndex index;
    index.rebuild(objects, {95, 96, ObjectIds::BossCameraOverride});
    assert((index.water == std::vector<int>{0, 1}));
    assert((index.contacts == std::vector<int>{0}));
    // Experimental marker is ignored for stable levels and only nearest
    // valid camera center wins; identical calls yield the same result.
    std::vector<SDL_FPoint> centers{{100, 100}, {500, 300}};
    const SDL_FPoint normal{450, 280};
    auto p = BossCameraOverride::resolve(normal, centers, false);
    assert(p.x == normal.x && p.y == normal.y);
    p = BossCameraOverride::resolve(normal, centers, true);
    assert(p.x == 500 && p.y == 300);
    p = BossCameraOverride::resolve(normal, {}, true);
    assert(p.x == normal.x && p.y == normal.y);
}
