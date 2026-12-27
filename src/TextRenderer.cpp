#include "TextRenderer.h"
#include "GraphicsEffects.h"
#include "AssetPath.h"
#include "TextSmoothing.h"

#include <SDL3_ttf/SDL_ttf.h>
#include <algorithm>
#include <cmath>
#include <deque>
#include <vector>
#include <unordered_map>

namespace {
std::unordered_map<int, TTF_Font*> gFontCache;
std::string gFontPath;
bool gTtfInited = false;
std::unordered_map<std::string, int> gDebugLabelWidthCache;
// Render text well above logical UI size, then downsample with linear filtering
// so menu and HUD text stays sharp without the chunky low-res edges.
constexpr int kFontRenderScale = 10;
// Keep two filtered samples per logical/native pixel for fractional placement.
constexpr int kTextDownsampleFactor = kFontRenderScale / 2;
float gTextScaleMultiplier = 1.0f;
bool gNativeTextResolutionEnabled = true;
constexpr SDL_ScaleMode kTextTextureScaleMode = SDL_SCALEMODE_LINEAR;
struct TextCacheEntry {
    SDL_Texture* tex = nullptr;
    int w = 0;
    int h = 0;
    int contentTextureW = 0, contentTextureH = 0, shadowPadding = 0;
    Uint64 lastUsedTicks = 0;
};
struct RendererTextCache {
    std::unordered_map<std::string, TextCacheEntry> entries;
    std::deque<std::string> order;
};
struct QueuedTextDraw {
    std::string text;
    SDL_Color color{};
    int x = 0;
    int y = 0;
    int scale = 1;
    float renderScaleX = 1.0f;
    float renderScaleY = 1.0f;
    float textMultiplier = 1.0f;
    bool clipEnabled = false;
    SDL_Rect clipRect{};
};
struct NativeTextOverlay {
    bool active = false;
    int logicalW = 0;
    int logicalH = 0;
    SDL_Rect outputRect{0, 0, 0, 0};
    std::vector<QueuedTextDraw> queue;
};
std::unordered_map<SDL_Renderer*, RendererTextCache> gTextCacheByRenderer;
std::unordered_map<SDL_Renderer*, NativeTextOverlay> gNativeTextOverlays;
constexpr size_t kMaxTextCacheEntries = 1024;

static std::string makeTextCacheKey(int scale, int rasterScaleKey, const std::string& text, const SDL_Color& color) {
    return std::to_string(scale) + "|" +
           std::to_string(rasterScaleKey) + "|" +
           std::to_string((int)color.r) + "," +
           std::to_string((int)color.g) + "," +
           std::to_string((int)color.b) + "," +
           std::to_string((int)color.a) + "|" + text;
}

float normalizedRasterScale(float rasterScale) {
    if (!std::isfinite(rasterScale)) return 1.0f;
    return std::clamp(rasterScale, 1.0f, 8.0f);
}

int rasterScaleKey(float rasterScale) {
    return std::max(1000, (int)std::lround(normalizedRasterScale(rasterScale) * 1000.0f));
}

TTF_Font* getFont(int scale, float rasterScale = 1.0f) {
    if (!gTtfInited || gFontPath.empty()) return nullptr;
    int pt = std::max(12, (int)std::lround((scale / 100.0f * 8 * kFontRenderScale) * normalizedRasterScale(rasterScale)));
    auto it = gFontCache.find(pt);
    if (it != gFontCache.end()) return it->second;
    TTF_Font* font = TTF_OpenFont(gFontPath.c_str(), pt);
    if (!font) return nullptr;
    TTF_SetFontHinting(font, TTF_HINTING_NORMAL);
    gFontCache[pt] = font;
    return font;
}

int effectiveTextScale(int scale) {
    const float m = std::clamp(gTextScaleMultiplier, 0.05f, 4.0f);
    return std::max(1, (int)std::lround((float)std::max(1, scale) * m * 100.0f));
}

void DrawTextColoredImmediate(SDL_Renderer* ren, float x, float y, float scaleX, float scaleY, int scale, const std::string& text, const SDL_Color& color, float rasterScale = 1.0f) {
    if (text.empty()) return;
    const int scaled = effectiveTextScale(scale);
    const float normalizedRaster = normalizedRasterScale(rasterScale);
    TTF_Font* font = getFont(scaled, normalizedRaster);
    if (!font) return;

    const SDL_Color fillColor = color;
    const SDL_Color outlineColor{0, 0, 0, 255};
    const int finalOutlinePx = std::max(1, scaled / 300);
    const int outlinePx = std::max(1, (int)std::lround((float)(finalOutlinePx * kFontRenderScale) * normalizedRaster));
    auto& rendererCache = gTextCacheByRenderer[ren];

    const int rasterKey = rasterScaleKey(normalizedRaster);
    const std::string key = makeTextCacheKey(scaled, rasterKey, text, fillColor)+(GraphicsEffects::blurEnabled()?"|blur":"|sharp");
    auto itCached = rendererCache.entries.find(key);
    if (itCached == rendererCache.entries.end()) {
        SDL_Surface* fillSurf = TTF_RenderText_Blended(font, text.c_str(), text.size(), fillColor);
        if (!fillSurf) return;
        SDL_Surface* outlineSurf = TTF_RenderText_Blended(font, text.c_str(), text.size(), outlineColor);
        if (!outlineSurf) {
            SDL_FreeSurface(fillSurf);
            return;
        }

        SDL_Surface* composed = SDL_CreateSurface(fillSurf->w + outlinePx * 2,
                                                  fillSurf->h + outlinePx * 2,
                                                  SDL_PIXELFORMAT_RGBA32);
        if (!composed) {
            SDL_FreeSurface(fillSurf);
            SDL_FreeSurface(outlineSurf);
            return;
        }
        SDL_FillSurfaceRect(composed, nullptr, SDL_MapSurfaceRGBA(composed, 0, 0, 0, 0));

        SDL_Rect od{outlinePx - outlinePx, outlinePx, outlineSurf->w, outlineSurf->h};
        SDL_BlitSurface(outlineSurf, nullptr, composed, &od);
        od = SDL_Rect{outlinePx + outlinePx, outlinePx, outlineSurf->w, outlineSurf->h};
        SDL_BlitSurface(outlineSurf, nullptr, composed, &od);
        od = SDL_Rect{outlinePx, outlinePx - outlinePx, outlineSurf->w, outlineSurf->h};
        SDL_BlitSurface(outlineSurf, nullptr, composed, &od);
        od = SDL_Rect{outlinePx, outlinePx + outlinePx, outlineSurf->w, outlineSurf->h};
        SDL_BlitSurface(outlineSurf, nullptr, composed, &od);
        SDL_Rect fd{outlinePx, outlinePx, fillSurf->w, fillSurf->h};
        SDL_BlitSurface(fillSurf, nullptr, composed, &fd);

        const int rasterWidth = composed->w, rasterHeight = composed->h;
        SDL_Surface* smoothed = DownsampleTextSurface(composed, kTextDownsampleFactor);
        // Add the blur after filtering at the cached texture resolution. The
        // padded output retains the original glyph dimensions and alignment.
        int shadowPadding = 0;
        const int contentTextureW = smoothed ? smoothed->w : 0;
        const int contentTextureH = smoothed ? smoothed->h : 0;
        const int shadowRadius = std::clamp((int)std::ceil((1.1f + scaled * .002f) * normalizedRaster), 1, 24);
        const Uint8 shadowOpacity = (Uint8)((unsigned(fillColor.a) * 170 + 127) / 255);
        SDL_Surface* shadowed = smoothed&&GraphicsEffects::blurEnabled() ? AddTextBlurShadow(smoothed, shadowRadius, shadowOpacity, shadowPadding) : nullptr;
        SDL_Surface* textureSurface = shadowed ? shadowed : smoothed;
        SDL_Texture* tex = textureSurface ? SDL_CreateTextureFromSurface(ren, textureSurface) : nullptr;
        if (!tex && shadowed) {
            shadowPadding = 0;
            tex = SDL_CreateTextureFromSurface(ren, smoothed);
        }
        if (shadowed) SDL_FreeSurface(shadowed);
        if (smoothed) SDL_FreeSurface(smoothed);
        SDL_FreeSurface(fillSurf);
        SDL_FreeSurface(outlineSurf);
        SDL_FreeSurface(composed);
        if (!tex) return;
        SDL_SetTextureScaleMode(tex, kTextTextureScaleMode);
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);

        TextCacheEntry entry;
        entry.tex = tex;
        // Preserve layout dimensions independently of the filtered texture size.
        entry.w = rasterWidth;
        entry.h = rasterHeight;
        entry.contentTextureW = contentTextureW;
        entry.contentTextureH = contentTextureH;
        entry.shadowPadding = shadowPadding;
        entry.lastUsedTicks = SDL_GetTicks();
        rendererCache.entries[key] = entry;
        rendererCache.order.push_back(key);
        itCached = rendererCache.entries.find(key);

        while (rendererCache.order.size() > kMaxTextCacheEntries) {
            const std::string& oldKey = rendererCache.order.front();
            auto itOld = rendererCache.entries.find(oldKey);
            if (itOld != rendererCache.entries.end()) {
                if (itOld->second.tex) SDL_DestroyTexture(itOld->second.tex);
                rendererCache.entries.erase(itOld);
            }
            rendererCache.order.pop_front();
        }
    }
    itCached->second.lastUsedTicks = SDL_GetTicks();

    const float textureDivisor = (float)kFontRenderScale * normalizedRaster;
    const auto& entry = itCached->second;
    const float contentW = std::max(1.0f, (float)entry.w / textureDivisor * scaleX);
    const float contentH = std::max(1.0f, (float)entry.h / textureDivisor * scaleY);
    const float padX = entry.shadowPadding * contentW / std::max(1, entry.contentTextureW);
    const float padY = entry.shadowPadding * contentH / std::max(1, entry.contentTextureH);
    SDL_FRect dst{x - padX, y - padY, contentW + padX * 2, contentH + padY * 2};
    SDL_RenderTexture(ren, itCached->second.tex, nullptr, &dst);
}
}

bool InitTextRenderer() {
    gFontPath = ResolveAssetPath("assets/Fonts/Main.ttf");
    if (gTtfInited) {
        for (auto& kv : gFontCache) {
            if (kv.second) TTF_CloseFont(kv.second);
        }
        gFontCache.clear();
        ClearTextRendererCache();
    }
    if (!gTtfInited) {
        gTtfInited = TTF_Init();
        if (!gTtfInited) {
            SDL_Log("TTF_Init failed: %s", SDL_GetError());
            gFontPath.clear();
            return false;
        }
    }
    TTF_Font* probeFont = TTF_OpenFont(gFontPath.c_str(), 16);
    if (!probeFont) {
        SDL_Log("TTF_OpenFont failed for '%s': %s", gFontPath.c_str(), SDL_GetError());
        gFontPath.clear();
        return false;
    }
    TTF_CloseFont(probeFont);
    return true;
}

void ShutdownTextRenderer() {
    for (auto& kv : gFontCache) {
        if (kv.second) TTF_CloseFont(kv.second);
    }
    gFontCache.clear();
    gDebugLabelWidthCache.clear();
    for (auto& byRenderer : gTextCacheByRenderer) {
        for (auto& kv : byRenderer.second.entries) {
            if (kv.second.tex) SDL_DestroyTexture(kv.second.tex);
        }
    }
    gTextCacheByRenderer.clear();
    gNativeTextOverlays.clear();
    if (gTtfInited) TTF_Quit();
    gTtfInited = false;
}

void ClearTextRendererCache(SDL_Renderer* ren) {
    auto clearRendererCache = [](RendererTextCache& cache) {
        for (auto& kv : cache.entries) {
            if (kv.second.tex) SDL_DestroyTexture(kv.second.tex);
        }
        cache.entries.clear();
        cache.order.clear();
    };

    if (ren) {
        auto it = gTextCacheByRenderer.find(ren);
        if (it == gTextCacheByRenderer.end()) return;
        clearRendererCache(it->second);
        if (it->second.entries.empty() && it->second.order.empty()) {
            gTextCacheByRenderer.erase(it);
        }
        return;
    }

    for (auto& byRenderer : gTextCacheByRenderer) {
        clearRendererCache(byRenderer.second);
    }
    gTextCacheByRenderer.clear();
    gNativeTextOverlays.clear();
}

void CollectTextRendererGarbage(Uint64 maxIdleMs, size_t targetEntriesPerRenderer) {
    const Uint64 now = SDL_GetTicks();
    for (auto rendererIt = gTextCacheByRenderer.begin(); rendererIt != gTextCacheByRenderer.end();) {
        auto& cache = rendererIt->second;

        for (auto entryIt = cache.entries.begin(); entryIt != cache.entries.end();) {
            const bool stale = (now >= entryIt->second.lastUsedTicks) &&
                               ((now - entryIt->second.lastUsedTicks) > maxIdleMs);
            if (!stale) {
                ++entryIt;
                continue;
            }
            if (entryIt->second.tex) SDL_DestroyTexture(entryIt->second.tex);
            entryIt = cache.entries.erase(entryIt);
        }

        while (cache.order.size() > targetEntriesPerRenderer) {
            const std::string oldKey = cache.order.front();
            cache.order.pop_front();
            auto itOld = cache.entries.find(oldKey);
            if (itOld == cache.entries.end()) continue;
            if (itOld->second.tex) SDL_DestroyTexture(itOld->second.tex);
            cache.entries.erase(itOld);
        }

        for (auto orderIt = cache.order.begin(); orderIt != cache.order.end();) {
            if (cache.entries.find(*orderIt) == cache.entries.end()) {
                orderIt = cache.order.erase(orderIt);
            } else {
                ++orderIt;
            }
        }

        if (cache.entries.empty()) {
            rendererIt = gTextCacheByRenderer.erase(rendererIt);
        } else {
            ++rendererIt;
        }
    }

    if (gDebugLabelWidthCache.size() > 2048) {
        gDebugLabelWidthCache.clear();
    }
}

void SetTextScaleMultiplier(float multiplier) {
    gTextScaleMultiplier = multiplier;
}

float GetTextScaleMultiplier() {
    return gTextScaleMultiplier;
}

void SetNativeTextResolutionEnabled(bool enabled) {
    if (gNativeTextResolutionEnabled == enabled) return;
    gNativeTextResolutionEnabled = enabled;
    ClearTextRendererCache();
}

bool GetNativeTextResolutionEnabled() {
    return gNativeTextResolutionEnabled;
}

void BeginNativeTextOverlay(SDL_Renderer* ren, int logicalW, int logicalH, const SDL_Rect& outputRect) {
    if (!ren) return;
    auto& overlay = gNativeTextOverlays[ren];
    overlay.active = logicalW > 0 && logicalH > 0 && outputRect.w > 0 && outputRect.h > 0;
    overlay.logicalW = logicalW;
    overlay.logicalH = logicalH;
    overlay.outputRect = outputRect;
    overlay.queue.clear();
}

// Draw the same queued glyphs/clips into either native output pixels or
// the logical canvas used for a modal backdrop. The renderer is at unit scale.
static void drawNativeTextOverlay(SDL_Renderer* ren,const NativeTextOverlay& overlay,const SDL_Rect& outputRect) {
    const float sx = (float)outputRect.w / (float)overlay.logicalW;
    const float sy = (float)outputRect.h / (float)overlay.logicalH;
    const bool savedClipEnabled = SDL_RenderClipEnabled(ren);
    SDL_Rect savedClip{};
    SDL_GetRenderClipRect(ren, &savedClip);
    for (const QueuedTextDraw& draw : overlay.queue) {
        const float drawScaleX = draw.renderScaleX * sx;
        const float drawScaleY = draw.renderScaleY * sy;
        const float nativeRasterScale = gNativeTextResolutionEnabled
            ? std::max(std::abs(drawScaleX), std::abs(drawScaleY))
            : 1.0f;
        SDL_Rect clip = outputRect;
        if (draw.clipEnabled) {
            const int left = (int)std::floor(outputRect.x + draw.clipRect.x * drawScaleX);
            const int top = (int)std::floor(outputRect.y + draw.clipRect.y * drawScaleY);
            const int right = (int)std::ceil(outputRect.x + (draw.clipRect.x + draw.clipRect.w) * drawScaleX);
            const int bottom = (int)std::ceil(outputRect.y + (draw.clipRect.y + draw.clipRect.h) * drawScaleY);
            const SDL_Rect transformed{left, top, right - left, bottom - top};
            if (!SDL_GetRectIntersection(&clip, &transformed, &clip)) continue;
        }
        if (savedClipEnabled && !SDL_GetRectIntersection(&clip, &savedClip, &clip)) continue;
        SDL_SetRenderClipRect(ren, &clip);
        ScopedTextScale queuedScale(draw.textMultiplier);
        DrawTextColoredImmediate(
            ren,
            (float)outputRect.x + (float)draw.x * drawScaleX,
            (float)outputRect.y + (float)draw.y * drawScaleY,
            drawScaleX,
            drawScaleY,
            draw.scale,
            draw.text,
            draw.color,
            nativeRasterScale);
    }
    SDL_SetRenderClipRect(ren, savedClipEnabled ? &savedClip : nullptr);
}

void FlushNativeTextOverlay(SDL_Renderer* ren, bool retainForBackdrop) {
    auto it = gNativeTextOverlays.find(ren);
    if (it == gNativeTextOverlays.end()) return;
    auto& overlay = it->second;
    if (overlay.active) drawNativeTextOverlay(ren,overlay,overlay.outputRect);
    if (!retainForBackdrop || !overlay.active) overlay.queue.clear();
    overlay.active = false;
}

void FlushNativeTextOverlay(SDL_Renderer* ren) {
    FlushNativeTextOverlay(ren,false);
}

bool CompositeRetainedNativeTextOverlay(SDL_Renderer* ren, SDL_Texture* target) {
    auto it=gNativeTextOverlays.find(ren);
    if(!ren || !target || it==gNativeTextOverlays.end())return false;
    auto& overlay=it->second;
    if(overlay.active || overlay.queue.empty() || overlay.logicalW<=0 || overlay.logicalH<=0)return false;

    float w=0,h=0;
    if(!SDL_GetTextureSize(target,&w,&h) || w<1 || h<1)return false;
    auto* previousTarget=SDL_GetRenderTarget(ren);
    const bool viewportSet=SDL_RenderViewportSet(ren),clipped=SDL_RenderClipEnabled(ren);
    SDL_Rect viewport{},clip{};
    SDL_GetRenderViewport(ren,&viewport);SDL_GetRenderClipRect(ren,&clip);
    float sx=1,sy=1;SDL_GetRenderScale(ren,&sx,&sy);
    int logicalW=0,logicalH=0;SDL_RendererLogicalPresentation presentation{};
    SDL_GetRenderLogicalPresentation(ren,&logicalW,&logicalH,&presentation);
    if(!SDL_SetRenderTarget(ren,target))return false;
    const bool ready=SDL_SetRenderLogicalPresentation(ren,0,0,SDL_LOGICAL_PRESENTATION_DISABLED) &&
        SDL_SetRenderScale(ren,1,1) && SDL_SetRenderViewport(ren,nullptr) && SDL_SetRenderClipRect(ren,nullptr);
    if(ready) {
        drawNativeTextOverlay(ren,overlay,{0,0,int(w),int(h)});
        // A retained title frame can be composited at most once.
        overlay.queue.clear();
    }
    const bool restored=SDL_SetRenderTarget(ren,previousTarget);
    if(restored) {
        SDL_SetRenderLogicalPresentation(ren,logicalW,logicalH,presentation);
        SDL_SetRenderScale(ren,sx,sy);
        SDL_SetRenderViewport(ren,viewportSet?&viewport:nullptr);
        SDL_SetRenderClipRect(ren,clipped?&clip:nullptr);
    }
    return ready&&restored;
}

void CancelNativeTextOverlay(SDL_Renderer* ren) {
    auto it = gNativeTextOverlays.find(ren);
    if (it == gNativeTextOverlays.end()) return;
    it->second.queue.clear();
    it->second.active = false;
}

void DrawGameText(SDL_Renderer* ren, int x, int y, int scale, const std::string& text) {
    DrawTextColored(ren, x, y, scale, text, SDL_Color{255, 255, 255, 255});
}

void DrawTextColored(SDL_Renderer* ren, int x, int y, int scale, const std::string& text, const SDL_Color& color) {
    if (text.empty()) return;
    auto overlayIt = gNativeTextOverlays.find(ren);
    if (overlayIt != gNativeTextOverlays.end() && overlayIt->second.active && SDL_GetRenderTarget(ren) != nullptr) {
        float sx = 1.0f;
        float sy = 1.0f;
        SDL_GetRenderScale(ren, &sx, &sy);
        QueuedTextDraw draw{text, color, x, y, scale, sx, sy};
        draw.textMultiplier = GetTextScaleMultiplier();
        draw.clipEnabled = SDL_RenderClipEnabled(ren);
        if (draw.clipEnabled) SDL_GetRenderClipRect(ren, &draw.clipRect);
        overlayIt->second.queue.push_back(std::move(draw));
        return;
    }

    float sx = 1.0f, sy = 1.0f;
    SDL_GetRenderScale(ren, &sx, &sy);
    const float rasterScale = gNativeTextResolutionEnabled ? std::max(std::abs(sx), std::abs(sy)) : 1.0f;
    DrawTextColoredImmediate(ren, (float)x, (float)y, 1.0f, 1.0f, scale, text, color, rasterScale);
}

int MeasureTextWidth(int scale, const std::string& text) {
    const int scaled = effectiveTextScale(scale);
    TTF_Font* font = getFont(scaled);
    if (!font) return 0;
    int w = 0;
    if (!TTF_GetStringSize(font, text.c_str(), text.size(), &w, nullptr)) return 0;
    const int finalOutlinePx = std::max(1, scaled / 300);
    const int outlinePx = finalOutlinePx * kFontRenderScale;
    return (w + outlinePx * 2) / kFontRenderScale;
}

int MeasureTextHeight(int scale) {
    const int scaled = effectiveTextScale(scale);
    TTF_Font* font = getFont(scaled);
    if (!font) return std::max(1, scaled / 10);
    return (TTF_GetFontHeight(font) + 2 * std::max(1, scaled / 300) * kFontRenderScale + kFontRenderScale - 1) / kFontRenderScale;
}

float FitTextMultiplier(int scale, const std::string& text, int width, int height) {
    return GetTextScaleMultiplier()*std::min({1.f,
        std::max(1,width)/float(std::max(1,MeasureTextWidth(scale,text))),
        std::max(1,height)/float(std::max(1,MeasureTextHeight(scale)))});
}

void DrawNumberCentered(SDL_Renderer* ren, int x, int y, int scale, int value) {
    std::string s = std::to_string(value);
    int textW = MeasureTextWidth(scale, s);
    DrawGameText(ren, x - textW / 2, y, scale, s);
}

void DrawDebugNumber(SDL_Renderer* ren, int x, int y, int scale, const std::string& label, int value) {
    DrawGameText(ren, x, y, scale, label);
    std::string cacheKey = std::to_string(effectiveTextScale(scale)) + "|" + label;
    int labelW = 0;
    auto it = gDebugLabelWidthCache.find(cacheKey);
    if (it != gDebugLabelWidthCache.end()) {
        labelW = it->second;
    } else {
        labelW = MeasureTextWidth(scale, label);
        gDebugLabelWidthCache[cacheKey] = labelW;
    }
    DrawGameText(ren, x + labelW + 8, y, scale, std::to_string(value));
}

