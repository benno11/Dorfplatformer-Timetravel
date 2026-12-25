#include "FpsCounterPolicy.h"
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "Failed line " << __LINE__ << ": " #x "\n"; return 1; } } while(false)
int main() {
    using namespace FpsCounter;
    CHECK(decode("both")==Mode::Both);
    CHECK(decode("render")==Mode::Render);
    CHECK(decode("update")==Mode::Update);
    CHECK(decode("unknown")==Mode::Both);
    CHECK(decode(encode(next(next(next(Mode::Both)))))==Mode::Both);
    CHECK(rows(Mode::Both,true)==2);
    CHECK(rows(Mode::Update,true)==1 && rows(Mode::Render,true)==1);
    CHECK(rows(Mode::Both,false)==1 && rows(Mode::Update,false)==1);
    for(const SDL_Rect box : {SDL_Rect{1440,20,440,900},SDL_Rect{220,90,90,130},SDL_Rect{20,50,24,28}}) {
        for(float scale : {.5f,1.f,4.f}) for(int pad : {0,96}) for(int count : {1,2}) {
            const auto card=layout(box,scale,pad,count);
            CHECK(card.panel.w>0 && card.panel.h>0);
            CHECK(card.panel.x>=box.x && card.panel.y>=box.y);
            CHECK(card.panel.x+card.panel.w==box.x+box.w);
            CHECK(card.panel.y+card.panel.h<=box.y+box.h);
            CHECK(card.panel.h==2*card.pad+count*card.rowHeight);
            CHECK(card.panel.w>2*card.pad && card.rowHeight>0);
        }
    }
    const auto normal=layout({0,0,1000,1000},1.f,0,2);
    const auto larger=layout({0,0,1000,1000},2.f,0,2);
    CHECK(larger.panel.w>normal.panel.w && larger.panel.h>normal.panel.h);
    CHECK(layout({0,0,10,10},4.f,96,2).panel.w==0);
    return 0;
}
