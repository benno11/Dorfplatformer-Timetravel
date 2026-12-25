#pragma once
#include "GraphicsPolicy.h"
#include <SDL3/SDL.h>
#include <vector>
#include <string>
#if defined(__APPLE__)
namespace GraphicsPlatform {
struct AppleDevices {
    size_t count = 0;
    std::string systemName, lowPowerName;
    std::vector<GraphicsPolicy::Option> exact;
};
AppleDevices appleDevices();
std::string metalRendererDevice(SDL_Renderer* renderer);
SDL_Renderer* createMetalRenderer(SDL_Window* window, const std::string& id);
}
#endif
