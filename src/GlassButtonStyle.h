#pragma once
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>

namespace GlassButton {
struct Material {
    SDL_Color top, bottom, edge;
};
// Dark translucent ink maintains light-text contrast even on a bright level;
// the colored, blurred scene remains visible underneath.
inline constexpr Material material(bool focused, bool destructive, bool disabled, bool blurred) {
    Material m = disabled ? Material{{48,53,60,165},{29,33,39,192},{164,174,183,100}} :
        destructive ? (focused ? Material{{113,64,74,144},{56,31,42,170},{255,220,220,248}} :
                                Material{{91,52,60,126},{43,27,34,160},{246,178,180,185}}) :
        focused ? Material{{81,107,130,142},{34,53,70,166},{239,249,255,255}} :
                  Material{{52,62,74,128},{22,30,42,158},{205,222,239,160}};
    if (!blurred) {
        m.top.a = std::max<Uint8>(m.top.a,214);
        m.bottom.a = std::max<Uint8>(m.bottom.a,234);
    }
    return m;
}
inline float radius(SDL_FRect r) {
    return std::clamp(std::min(r.w,r.h)*.20f,0.f,22.f);
}

// A small fixed triangle fan. Reuse its outline for both the blur mask and
// the gradient face, so no rectangular blur leaks beyond rounded corners.
inline constexpr int arcPoints=7, perimeter=4*arcPoints;
inline constexpr std::array<SDL_FPoint,arcPoints> quarter{{
    {0,-1},{.258819f,-.965926f},{.5f,-.866025f},{.707107f,-.707107f},
    {.866025f,-.5f},{.965926f,-.258819f},{1,0}
}};
inline constexpr auto indices=[] {
    std::array<int,perimeter*3> result{};
    for(int i=0;i<perimeter;++i) {
        result[i*3]=0; result[i*3+1]=i+1; result[i*3+2]=(i+1)%perimeter+1;
    }
    return result;
}();
struct Mesh {
    std::array<SDL_Vertex,perimeter+1> vertices{};
    std::array<SDL_FPoint,perimeter+1> outline{};
};
inline Mesh mesh(SDL_FRect r,float cornerRadius) {
    Mesh result;
    const float rad=std::clamp(cornerRadius,0.f,std::max(0.f,std::min(r.w,r.h)*.5f));
    const SDL_FPoint centers[]={{r.x+r.w-rad,r.y+rad},{r.x+r.w-rad,r.y+r.h-rad},
        {r.x+rad,r.y+r.h-rad},{r.x+rad,r.y+rad}};
    result.vertices[0].position={r.x+r.w*.5f,r.y+r.h*.5f};
    for(int c=0;c<4;++c) for(int i=0;i<arcPoints;++i) {
        auto p=quarter[i];
        if(c==1)p={-p.y,p.x};
        else if(c==2)p={-p.x,-p.y};
        else if(c==3)p={p.y,-p.x};
        const int n=c*arcPoints+i;
        result.outline[n]={centers[c].x+p.x*rad,centers[c].y+p.y*rad};
        result.vertices[n+1].position=result.outline[n];
    }
    result.outline.back()=result.outline.front();
    return result;
}
inline SDL_FColor shade(SDL_Color top,SDL_Color bottom,float t,Uint8 alpha) {
    t=std::clamp(t,0.f,1.f);
    auto channel=[&](Uint8 a,Uint8 b){return (a+(b-a)*t)/255.f;};
    return {channel(top.r,bottom.r),channel(top.g,bottom.g),channel(top.b,bottom.b),
        channel(top.a,bottom.a)*(alpha/255.f)};
}
}
