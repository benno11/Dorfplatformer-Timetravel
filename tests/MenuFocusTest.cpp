#include "MenuFocus.h"
#include "SlimMenuLayout.h"
#include "TitleMenuLayout.h"
#include <array>
#include <cassert>
#include <cstdio>
using MenuFocus::Direction;
int main() {
    // Deliberately scrambled declaration order; geometry, not index, wins.
    const std::array<SDL_Rect,7> rects{{
        {200,100,80,40},{200,220,80,40},{340,100,80,40},
        {20,100,120,40},{200,160,80,40},{340,220,80,40},{0,0,0,0}
    }};
    assert(MenuFocus::move(0,rects,Direction::Left)==3);
    assert(MenuFocus::move(0,rects,Direction::Right)==2);
    assert(MenuFocus::move(0,rects,Direction::Down)==4);
    assert(MenuFocus::move(4,rects,Direction::Down)==1);
    assert(MenuFocus::move(1,rects,Direction::Up)==4);
    assert(MenuFocus::move(2,rects,Direction::Right)==2);
    assert(MenuFocus::move(3,rects,Direction::Up)==3);
    const std::array<SDL_Rect,3> list{{{10,0,101,40},{10,50,100,40},{10,100,101,40}}};
    assert(MenuFocus::move(1,list,Direction::Left)==1);
    assert(MenuFocus::move(1,list,Direction::Right)==1);
    assert(MenuFocus::move(1,list,Direction::Up)==0);
    assert(MenuFocus::move(1,list,Direction::Down)==2);
    // Actual title layout: Settings / Play / Editor, Quick Launch beneath.
    const auto title=TitleMenuLayout::build(960,540,1.f,true,110,24,270,480);
    auto titleRect=[&](int i){const auto r=i==title.count?title.quickLaunch:title.buttons[i];return SDL_Rect{r.x,r.y,r.w,r.h};};
    assert(MenuFocus::move(1,4,Direction::Left,titleRect)==0);
    assert(MenuFocus::move(1,4,Direction::Right,titleRect)==2);
    assert(MenuFocus::move(1,4,Direction::Down,titleRect)==3);
    assert(MenuFocus::move(3,4,Direction::Up,titleRect)==1);
    // The actual slim layout supports a sidebar and scrollable body. The
    // next clipped row remains reachable vertically, while sideways focus
    // only targets visible controls.
    using namespace SlimMenuLayout;
    std::vector<Item> data{{100,50,Align::Start,Align::Start}};
    for(int i=0;i<12;++i)data.push_back({220,50,Align::Center,Align::Start});
    const auto layout=build(960,540,1.f,Align::Center,Align::Center,data,0,0,0,0,false,0,0,true);
    std::vector<size_t> indices;for(size_t i=0;i<data.size();++i)indices.push_back(i);
    ScrollPositions scroll{};
    const SDL_Rect exit{900,20,30,30};
    assert(moveFocus(layout,indices,exit,0,scroll,Direction::Right)==1);
    assert(moveFocus(layout,indices,exit,1,scroll,Direction::Left)==0);
    int current=1;
    for(int i=2;i<=12;++i) {
        current=moveFocus(layout,indices,exit,current,scroll,Direction::Down);
        assert(current==i);scroll=reveal(layout,indices[current],scroll);
    }
    assert(scroll[1]>0);
    SDL_Event e{};e.type=SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    e.gbutton.button=SDL_GAMEPAD_BUTTON_DPAD_LEFT;
    assert(MenuFocus::fromEvent(e)==Direction::Left);
    e.gbutton.button=SDL_GAMEPAD_BUTTON_DPAD_RIGHT;
    assert(MenuFocus::fromEvent(e)==Direction::Right);
    e.gbutton.button=SDL_GAMEPAD_BUTTON_DPAD_UP;
    assert(MenuFocus::fromEvent(e)==Direction::Up);
    e.gbutton.button=SDL_GAMEPAD_BUTTON_DPAD_DOWN;
    assert(MenuFocus::fromEvent(e)==Direction::Down);
    e.type=SDL_EVENT_GAMEPAD_BUTTON_UP;
    assert(MenuFocus::fromEvent(e)==Direction::None);
    std::puts("Directional menu focus geometry and D-pad input passed");
}
