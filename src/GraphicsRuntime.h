#pragma once
#include "GraphicsPolicy.h"
#include <SDL3/SDL.h>
#include <memory>

class GraphicsRuntime {
public:
    GraphicsRuntime();
    ~GraphicsRuntime();
    GraphicsRuntime(const GraphicsRuntime&) = delete;
    GraphicsRuntime& operator=(const GraphicsRuntime&) = delete;

    GraphicsPolicy::State state;
    // Mesa selection must be applied before any video/GL initialization.
    void prepareBeforeVideo();
    SDL_Renderer* create(SDL_Window* window);
    // Call after destroying the renderer, before SDL_Quit.
    void release() noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
