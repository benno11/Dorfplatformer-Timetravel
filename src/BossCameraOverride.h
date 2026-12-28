#pragma once
#include <SDL3/SDL.h>
#include <limits>
#include <vector>

// The same deterministic center is used by boss physics and rendering.
namespace BossCameraOverride {
inline SDL_FPoint resolve(SDL_FPoint normal, const std::vector<SDL_FPoint>& centers, bool enabled) {
    if (!enabled) return normal;
    SDL_FPoint result = normal;
    double best = std::numeric_limits<double>::infinity();
    for (const auto& center : centers) {
        const double dx = double(center.x) - normal.x, dy = double(center.y) - normal.y;
        const double distance = dx * dx + dy * dy;
        if (distance < best) { best = distance; result = center; }
    }
    return result;
}
}
