#include "EditorObjectTools.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <random>

int main() {
    std::vector<ObjectInstance> objects(7);
    const int layers[]={3,0,9,3,1,0,1};
    for(size_t i=0;i<objects.size();++i)objects[i].layer=layers[i];
    std::vector<int> order;
    EditorObjects::renderOrder(objects,order);
    assert(order==(std::vector<int>{1,5,4,6,0,3,2}));
    objects[2].layer=-1;
    EditorObjects::renderOrder(objects,order);
    assert(order==(std::vector<int>{2,1,5,4,6,0,3}));
    objects.clear();
    EditorObjects::renderOrder(objects,order);
    assert(order.empty());
    // Compare the stable layer order against the previous algorithm.
    std::mt19937 rng(223);
    for(int count:{1,100,1000,10000}) {
        objects.resize(count);
        for(auto& object:objects)object.layer=rng()%10;
        std::vector<int> expected(count);
        std::iota(expected.begin(),expected.end(),0);
        std::stable_sort(expected.begin(),expected.end(),[&](int a,int b){return objects[a].layer<objects[b].layer;});
        EditorObjects::renderOrder(objects,order);
        assert(order==expected);
    }
}
