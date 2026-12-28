#pragma once
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <limits>

namespace MenuFocus {
enum class Direction { None, Left, Right, Up, Down };
inline bool vertical(Direction d){return d==Direction::Up||d==Direction::Down;}
inline Direction fromEvent(const SDL_Event& e) {
    if(e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        switch(e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT:return Direction::Left;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:return Direction::Right;
        case SDL_GAMEPAD_BUTTON_DPAD_UP:return Direction::Up;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN:return Direction::Down;
        default:break;
        }
    } else if(e.type==SDL_EVENT_KEY_DOWN) {
        switch(e.key.key) {
        case SDLK_LEFT:return Direction::Left;
        case SDLK_RIGHT:return Direction::Right;
        case SDLK_UP:return Direction::Up;
        case SDLK_DOWN:return Direction::Down;
        default:break;
        }
    }
    return Direction::None;
}
// Choose the nearest control in the requested screen-space half-plane.
// Favor the same row/column and never wrap to a control in the opposite direction.
template<class RectAt> int move(int selected,int count,Direction direction,RectAt rectAt) {
    if(direction==Direction::None||count<=0)return selected;
    if(selected<0||selected>=count)selected=0;
    const auto origin=rectAt(selected);
    if(origin.w<=0||origin.h<=0)return selected;
    const double ox=origin.x+origin.w*.5,oy=origin.y+origin.h*.5;
    const bool y=vertical(direction);
    const int sign=direction==Direction::Left||direction==Direction::Up?-1:1;
    double best=std::numeric_limits<double>::infinity();
    int result=selected;
    for(int i=0;i<count;++i) {
        if(i==selected)continue;
        const auto candidate=rectAt(i);
        if(candidate.w<=0||candidate.h<=0)continue;
        const double dx=candidate.x+candidate.w*.5-ox,dy=candidate.y+candidate.h*.5-oy;
        const double primary=sign*(y?dy:dx),cross=std::abs(y?dx:dy);
        // Ignore rounding differences between controls in a vertical/horizontal list.
        if(primary<2.0||primary<cross*.3)continue;
        const double halfExtent=(y?double(origin.w)+candidate.w:double(origin.h)+candidate.h)*.5;
        const double gap=std::max(0.,cross-halfExtent);
        const double score=primary+cross*2.+gap*3.;
        if(score<best){best=score;result=i;}
    }
    return result;
}
template<class Rects> int move(int selected,const Rects& rects,Direction d) {
    return move(selected,int(rects.size()),d,[&](int i){return rects[i];});
}
}
