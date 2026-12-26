#pragma once
#include <algorithm>
#include <cmath>
#include <optional>

namespace BossTeleport {
struct Point { float x, y; };
struct Bounds { float left, top, right, bottom; };
inline bool valid(Bounds b) {
    return std::isfinite(b.left) && std::isfinite(b.top) && std::isfinite(b.right) &&
        std::isfinite(b.bottom) && b.left <= b.right && b.top <= b.bottom;
}
inline Bounds intersect(Bounds a, Bounds b) {
    return {std::max(a.left,b.left),std::max(a.top,b.top),
            std::min(a.right,b.right),std::min(a.bottom,b.bottom)};
}
inline Bounds centers(Bounds view, float width, float height, float margin = 1.f) {
    const float x = width * .5f + margin, y = height * .5f + margin;
    return {view.left+x,view.top+y,view.right-x,view.bottom-y};
}
inline Bounds inset(Bounds b, float pad) {
    const Bounds inner{b.left+pad,b.top+pad,b.right-pad,b.bottom-pad};
    return valid(inner) ? inner : b;
}
inline bool contains(Bounds b, Point p) {
    return valid(b) && std::isfinite(p.x) && std::isfinite(p.y) &&
        p.x >= b.left && p.x <= b.right && p.y >= b.top && p.y <= b.bottom;
}
template<class Solid>
bool blocked(Bounds allowed, Point p, Solid&& solid) {
    // Reject the entire off-screen hitbox before asking the tile map.
    return !contains(allowed,p) || solid(p.x,p.y);
}
// Every path (including fallback) validates both visibility and tile collision.
// Random attempts retain the old behavior; a bounded grid searches the rest
// of the view if the preferred region is crowded. Never commit an invalid point.
template<class Solid, class Random>
std::optional<Point> find(Bounds allowed, Bounds preferred, Point previous,
                          float step, Solid&& solid, Random&& random) {
    if (!valid(allowed)) return std::nullopt;
    preferred = intersect(allowed,preferred);
    if (!valid(preferred)) preferred = allowed;
    auto clear = [&](Point p) { return !blocked(allowed,p,solid); };
    auto candidate = [&](Bounds b) {
        const float rx=std::clamp(float(random()),0.f,1.f), ry=std::clamp(float(random()),0.f,1.f);
        return Point{b.left+(b.right-b.left)*rx,b.top+(b.bottom-b.top)*ry};
    };
    for (int attempt=0;attempt<32;++attempt) {
        const auto p=candidate(preferred);
        if (clear(p)) return p;
    }
    auto scan = [&](Bounds b) -> std::optional<Point> {
        const float stride=std::max(1.f,step);
        const int nx=std::max(1,int(std::min(128.f,std::ceil((b.right-b.left)/stride))));
        const int ny=std::max(1,int(std::min(128.f,std::ceil((b.bottom-b.top)/stride))));
        // Search from the bottom upward for the final boss's upward attack.
        for(int y=ny;y>=0;--y) for(int x=0;x<=nx;++x) {
            Point p{b.left+(b.right-b.left)*x/nx,b.top+(b.bottom-b.top)*y/ny};
            if(clear(p)) return p;
        }
        return std::nullopt;
    };
    if(auto p=scan(preferred)) return p;
    if(auto p=scan(allowed)) return p;
    if(clear(previous)) return previous;
    return std::nullopt;
}
}
