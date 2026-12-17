#pragma once
#include "ModalBackdrop.h"
#include <array>
#include <cmath>

namespace TouchControlStyle {
constexpr int kArcSegments = 8;
constexpr int kPerimeter = 4 * (kArcSegments + 1);

inline std::array<SDL_FPoint, kPerimeter + 1> roundedOutline(const SDL_FRect& rect) {
    std::array<SDL_FPoint, kPerimeter + 1> points{};
    const float radius = std::min(rect.w, rect.h) * 0.22f;
    const SDL_FPoint centers[] = {
        {rect.x + rect.w - radius, rect.y + radius},
        {rect.x + rect.w - radius, rect.y + rect.h - radius},
        {rect.x + radius, rect.y + rect.h - radius},
        {rect.x + radius, rect.y + radius}
    };
    constexpr float pi = 3.14159265358979323846f;
    int index = 0;
    for (int corner = 0; corner < 4; ++corner) {
        for (int segment = 0; segment <= kArcSegments; ++segment) {
            const float angle = (corner - 1 + float(segment) / kArcSegments) * pi * 0.5f;
            points[index++] = {centers[corner].x + std::cos(angle) * radius,
                               centers[corner].y + std::sin(angle) * radius};
        }
    }
    points.back() = points.front();
    return points;
}

// Convert a source icon into a white alpha silhouette once when loading it.
// RGB is white even at transparent edges to avoid dark bilinear fringes.
// The original surface and its alpha coverage remain unchanged.
inline SDL_Surface* whiteIconSurface(SDL_Surface* source) {
    if (!source) return nullptr;
    auto* white = SDL_ConvertSurface(source, SDL_PIXELFORMAT_RGBA32);
    if (!white) return nullptr;
    if (!SDL_LockSurface(white)) { SDL_DestroySurface(white); return nullptr; }
    for (int y = 0; y < white->h; ++y) {
        auto* pixel = static_cast<Uint8*>(white->pixels) + y * white->pitch;
        for (int x = 0; x < white->w; ++x, pixel += 4) {
            pixel[0] = pixel[1] = pixel[2] = 255;
        }
    }
    SDL_UnlockSurface(white);
    return white;
}

// Draw the actual blurred scene only inside the rounded geometry. Sampling
// uses canvas coordinates, so the background aligns with the scene underneath.
inline void draw(SDL_Renderer* renderer, const SDL_FRect& rect, const ModalBackdrop* backdrop,
                 bool active = false) {
    if (rect.w <= 0 || rect.h <= 0) return;
    const auto outline = roundedOutline(rect);
    std::array<SDL_Vertex, kPerimeter + 1> vertices{};
    std::array<int, kPerimeter * 3> indices{};
    vertices[0].position = {rect.x + rect.w * 0.5f, rect.y + rect.h * 0.5f};
    for (int i = 0; i < kPerimeter; ++i) {
        vertices[i + 1].position = outline[i];
        indices[i * 3] = 0;
        indices[i * 3 + 1] = i + 1;
        indices[i * 3 + 2] = (i + 1) % kPerimeter + 1;
    }
    SDL_BlendMode previousBlend = SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawBlendMode(renderer, &previousBlend);
    Uint8 oldR=0,oldG=0,oldB=0,oldA=255;
    SDL_GetRenderDrawColor(renderer,&oldR,&oldG,&oldB,&oldA);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    bool blurred = false;
    if (backdrop && backdrop->texture() && backdrop->sourceWidth() > 0 && backdrop->sourceHeight() > 0) {
        for (auto& vertex : vertices) {
            vertex.color = {1, 1, 1, 1};
            vertex.tex_coord = {
                std::clamp(vertex.position.x / backdrop->sourceWidth(), 0.0f, 1.0f),
                std::clamp(vertex.position.y / backdrop->sourceHeight(), 0.0f, 1.0f)};
        }
        SDL_SetTextureBlendMode(backdrop->texture(), SDL_BLENDMODE_NONE);
        blurred = SDL_RenderGeometry(renderer, backdrop->texture(), vertices.data(),
            int(vertices.size()), indices.data(), int(indices.size()));
    }
    // A translucent tint maintains label/icon contrast. If a render target
    // cannot be allocated, retain the rounded control with a stronger tint.
    const SDL_FColor tint = active
        ? SDL_FColor{0.30f, 0.46f, 0.62f, blurred ? 0.67f : 0.88f}
        : SDL_FColor{0.10f, 0.16f, 0.23f, blurred ? 0.44f : 0.76f};
    for (auto& vertex : vertices) vertex.color = tint;
    SDL_RenderGeometry(renderer, nullptr, vertices.data(), int(vertices.size()), indices.data(), int(indices.size()));
    SDL_SetRenderDrawColor(renderer, 218, 233, 248, 190);
    SDL_RenderLines(renderer, outline.data(), int(outline.size()));
    SDL_SetRenderDrawColor(renderer,oldR,oldG,oldB,oldA);
    SDL_SetRenderDrawBlendMode(renderer, previousBlend);
}
}
