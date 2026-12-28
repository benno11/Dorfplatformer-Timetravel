#include "ParallaxRenderer.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kParallaxBaseWidthFactor = 0.75f;
constexpr float kParallaxBaseHeightFactor = 0.75f;

const Frame* FindBgFrameIn(const std::unordered_map<std::string, Frame>& frameByName, const char* name) {
    if (!name) return nullptr;
    auto it = frameByName.find(name);
    if (it != frameByName.end()) return &it->second;
    const std::string s(name);
    if (s.size() > 4 && s.substr(s.size() - 4) == ".png") {
        auto itNoExt = frameByName.find(s.substr(0, s.size() - 4));
        if (itNoExt != frameByName.end()) return &itNoExt->second;
    }
    return nullptr;
}
}

void RenderParallaxBackground(
    SDL_Renderer* ren,
    int currentWorldId,
    bool wrapY,
    float camX,
    float camY,
    int mapW,
    int mapH,
    int tileSize,
    int worldViewW,
    int worldViewH,
    const std::array<float, 3>& parallaxLayerScales,
    const ParallaxWorldAssets& world1,
    const ParallaxWorldAssets& world2,
    const ParallaxWorldAssets& world4,
    const ParallaxWorldAssets& world5,
    PartialFrameBudget::Deadline* deadline
) {
    const auto allowed = [&] { return !deadline || deadline->allow([] { return SDL_GetTicksNS(); }); };
    const ParallaxWorldAssets* active = &world1;
    const char* layerBackName = "far.png";
    const char* layerMidName = "middle.png";
    const char* layerMidAltName = nullptr;
    const char* layerFrontName = "front.png";
    const char* layerFrontAltName = nullptr;
    bool repeatVertically = wrapY;

    if (currentWorldId == 2 && world2.texture) {
        active = &world2;
    } else if (currentWorldId == 4 && world4.texture) {
        active = &world4;
        layerMidName = "mid.png";
        layerMidAltName = "middle.png";
    } else if (currentWorldId == 5 && world5.texture) {
        active = &world5;
        repeatVertically = true;
    } else if (currentWorldId == 3) {
        repeatVertically = true;
    }

    if (!active->texture || !active->framesByName) return;

    const Frame* parallaxLayer0 = FindBgFrameIn(*active->framesByName, layerBackName);
    const Frame* parallaxLayer1 = FindBgFrameIn(*active->framesByName, layerMidName);
    if (!parallaxLayer1 && layerMidAltName) {
        parallaxLayer1 = FindBgFrameIn(*active->framesByName, layerMidAltName);
    }
    const Frame* parallaxLayer2 = FindBgFrameIn(*active->framesByName, layerFrontName);
    if (!parallaxLayer2 && layerFrontAltName) {
        parallaxLayer2 = FindBgFrameIn(*active->framesByName, layerFrontAltName);
    }
    if ((!parallaxLayer0 || !parallaxLayer1 || !parallaxLayer2) && active->frameList && !active->frameList->empty()) {
        const size_t n = active->frameList->size();
        if (!parallaxLayer0) parallaxLayer0 = &(*active->frameList)[0];
        if (!parallaxLayer1) parallaxLayer1 = &(*active->frameList)[std::min<size_t>(1, n - 1)];
        if (!parallaxLayer2) parallaxLayer2 = &(*active->frameList)[std::min<size_t>(2, n - 1)];
    }

    if (!parallaxLayer0 && !parallaxLayer1 && !parallaxLayer2) return;

    struct Layer {
        const Frame* frame;
        Uint8 alpha;
        float scale;
        float horizontalFactor;
        float verticalFactor;
    };
    Layer layers[3] = {
        {parallaxLayer0, 255, parallaxLayerScales[0], 0.22f, 0.22f},
        {parallaxLayer1, 255, parallaxLayerScales[1], 0.50f, 0.50f},
        {parallaxLayer2, 255, parallaxLayerScales[2], 0.78f, 0.78f}
    };

    // Atlas layers may have different dimensions/rotation. Fit one shared
    // canvas, then scale each layer into it instead of fitting each separately.
    const Frame* canvas = parallaxLayer1 ? parallaxLayer1 : (parallaxLayer0 ? parallaxLayer0 : parallaxLayer2);
    const float canvasW = static_cast<float>(canvas->rotated ? canvas->rect.h : canvas->rect.w);
    const float canvasH = static_cast<float>(canvas->rotated ? canvas->rect.w : canvas->rect.h);
    if (canvasW <= 0 || canvasH <= 0) return;
    const float fitScale = std::min(worldViewW * kParallaxBaseWidthFactor / canvasW,
                                    worldViewH * kParallaxBaseHeightFactor / canvasH);
    SDL_SetTextureBlendMode(active->texture, SDL_BLENDMODE_BLEND);
    for (const auto& layer : layers) {
        if (!allowed()) break;
        const Frame* f = layer.frame;
        if (!f) continue;
        const float parallaxScale = std::max(0.01f, fitScale * layer.scale);
        const int fw = std::max(1, (int)std::lround(canvasW * parallaxScale));
        const int fh = std::max(1, (int)std::lround(canvasH * parallaxScale));
        if (fw <= 0 || fh <= 0) continue;

        const float oxRaw = camX * layer.horizontalFactor;
        const float mapCamSpanY = std::max(1.0f, (float)(mapH * tileSize - worldViewH));
        const float parallaxCamY = mapCamSpanY - camY;
        const float normalizedY = wrapY ? parallaxCamY / mapCamSpanY
            : std::clamp(parallaxCamY / mapCamSpanY, 0.0f, 1.0f);
        float oy = normalizedY * ((float)fh * layer.verticalFactor);
        if (repeatVertically) {
            oy = std::fmod(oy, (float)fh);
            if (oy < 0) oy += (float)fh;
        }

        float ox = std::fmod(oxRaw, (float)fw);
        if (ox < 0.0f) ox += (float)fw;
        const float yF = (float)worldViewH - (float)fh + oy;
        const int y = (int)std::floor(yF);

        SDL_SetTextureAlphaMod(active->texture, layer.alpha);
        const int startTileY = repeatVertically ? -1 : 0;
        const int endTileY = repeatVertically ? (worldViewH / fh + 1) : 0;
        for (int tileY = startTileY; tileY <= endTileY && allowed(); ++tileY) {
            const int dstY = repeatVertically ? (int)(tileY * fh - oy) : y;
            for (int x = -1; x <= worldViewW / fw + 1 && allowed(); ++x) {
                SDL_Rect dst{
                    (int)(x * fw - ox),
                    dstY,
                    fw,
                    fh
                };
                renderFrame(ren, active->texture, *f, dst);
            }
        }
    }
    SDL_SetTextureAlphaMod(active->texture, 255);
}
