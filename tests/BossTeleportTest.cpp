#include "BossTeleport.h"
#include <iostream>
#include <limits>
#define CHECK(x) do { if (!(x)) { std::cerr << "Failed line " << __LINE__ << ": " #x "\n"; return 1; } } while(false)

int main() {
    using namespace BossTeleport;
    const Bounds allowed=centers({100,200,300,400},28,28);
    CHECK(contains(allowed,{115,215}));
    CHECK(contains(allowed,{285,385}));
    int calls=0;
    auto clear=[&](float,float){++calls;return false;};
    CHECK(blocked(allowed,{114,300},clear));
    CHECK(blocked(allowed,{286,300},clear));
    CHECK(blocked(allowed,{200,214},clear));
    CHECK(blocked(allowed,{200,386},clear));
    CHECK(blocked(allowed,{std::numeric_limits<float>::quiet_NaN(),300},clear));
    CHECK(calls==0); // off-screen candidates never reach tile collision.
    CHECK(!blocked(allowed,{200,300},clear));
    auto random=[](){return .5f;};
    const auto normal=find(allowed,{130,310,270,375},{200,220},8,clear,random);
    CHECK(normal && contains(allowed,*normal));
    CHECK(normal->y>=310 && normal->y<=375);
    // All random and lower-half grid attempts fail. Search the rest of the
    // viewport; never commit the last blocked random sample.
    auto upperOnly=[](float,float y){return y>250;};
    auto fallback=find(allowed,{130,310,270,375},{50,50},8,upperOnly,random);
    CHECK(fallback && contains(allowed,*fallback) && !upperOnly(fallback->x,fallback->y));
    // Final boss relocation is at the lowest legal on-screen point.
    const auto bottom=find(allowed,{allowed.left,allowed.bottom,allowed.right,allowed.bottom},{200,100},8,clear,random);
    CHECK(bottom && bottom->y==allowed.bottom);
    const auto allSolid=[](float,float){return true;};
    CHECK(!find(allowed,allowed,{50,50},8,allSolid,random));
    const auto tiny=centers({10,10,20,20},28,28);
    CHECK(!valid(tiny));
    CHECK(!find(tiny,tiny,{15,15},8,clear,random));
    CHECK(!valid(intersect(allowed,{0,0,10,10})));
    const auto resized=centers({180,220,260,300},28,28);
    CHECK(blocked(resized,*normal,clear));
    auto recovered=find(resized,resized,*normal,4,clear,random);
    CHECK(recovered && contains(resized,*recovered));
    return 0;
}
