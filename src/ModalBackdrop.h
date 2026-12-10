#pragma once
#include <SDL3/SDL.h>
#include <algorithm>

// Two low-resolution GPU passes, with no CPU readback. The renderer's
// render-target state is restored before the caller draws its sharp popup.
class ModalBackdrop {
    SDL_Texture* half_ = nullptr;
    SDL_Texture* blurred_ = nullptr;
    int w_ = 0, h_ = 0;
    bool valid_ = false;
public:
    ModalBackdrop() = default;
    ModalBackdrop(const ModalBackdrop&) = delete;
    ModalBackdrop& operator=(const ModalBackdrop&) = delete;
    ~ModalBackdrop() { reset(); }
    void reset() {
        if (half_) SDL_DestroyTexture(half_);
        if (blurred_) SDL_DestroyTexture(blurred_);
        half_ = blurred_ = nullptr; w_ = h_ = 0; valid_ = false;
    }
    bool capture(SDL_Renderer* renderer, SDL_Texture* source) {
        valid_ = false;
        float w=0,h=0;
        if (!renderer || !source || !SDL_GetTextureSize(source,&w,&h) || w<1 || h<1) return false;
        if (!half_ || !blurred_ || w_!=(int)w || h_!=(int)h) {
            reset(); w_=(int)w; h_=(int)h;
            half_=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,
                std::max(1,w_/4),std::max(1,h_/4));
            blurred_=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,
                std::max(1,w_/16),std::max(1,h_/16));
            if (!half_ || !blurred_) { reset(); return false; }
            SDL_SetTextureScaleMode(half_,SDL_SCALEMODE_LINEAR);
            SDL_SetTextureScaleMode(blurred_,SDL_SCALEMODE_LINEAR);
            SDL_SetTextureBlendMode(half_,SDL_BLENDMODE_NONE);
        }
        auto* oldTarget=SDL_GetRenderTarget(renderer);
        const bool viewportSet=SDL_RenderViewportSet(renderer), clipped=SDL_RenderClipEnabled(renderer);
        SDL_Rect viewport{},clip{};
        SDL_GetRenderViewport(renderer,&viewport); SDL_GetRenderClipRect(renderer,&clip);
        float sx=1,sy=1; SDL_GetRenderScale(renderer,&sx,&sy);
        int logicalW=0,logicalH=0; SDL_RendererLogicalPresentation presentation{};
        SDL_GetRenderLogicalPresentation(renderer,&logicalW,&logicalH,&presentation);
        SDL_ScaleMode oldScale=SDL_SCALEMODE_NEAREST;
        SDL_BlendMode oldBlend=SDL_BLENDMODE_NONE;
        SDL_GetTextureScaleMode(source,&oldScale);
        SDL_GetTextureBlendMode(source,&oldBlend);
        SDL_SetTextureScaleMode(source,SDL_SCALEMODE_LINEAR);
        SDL_SetTextureBlendMode(source,SDL_BLENDMODE_NONE);
        // Select SDL3's floating-point overload explicitly: GameSupport.h adds
        // SDL_Rect overloads that can also be visible in unity build units.
        auto pass=[&](SDL_Texture* from,SDL_Texture* to) {
            if (!SDL_SetRenderTarget(renderer,to)) return false;
            SDL_SetRenderLogicalPresentation(renderer,0,0,SDL_LOGICAL_PRESENTATION_DISABLED);
            SDL_SetRenderScale(renderer,1,1);
            SDL_SetRenderViewport(renderer,nullptr);
            SDL_SetRenderClipRect(renderer,nullptr);
            return SDL_RenderTexture(renderer,from,static_cast<const SDL_FRect*>(nullptr),static_cast<const SDL_FRect*>(nullptr));
        };
        bool success=pass(source,half_) && pass(half_,blurred_);
        bool restored=SDL_SetRenderTarget(renderer,oldTarget);
        if (restored) {
            SDL_SetRenderLogicalPresentation(renderer,logicalW,logicalH,presentation);
            SDL_SetRenderScale(renderer,sx,sy);
            SDL_SetRenderViewport(renderer,viewportSet?&viewport:nullptr);
            SDL_SetRenderClipRect(renderer,clipped?&clip:nullptr);
        }
        SDL_SetTextureScaleMode(source,oldScale);
        SDL_SetTextureBlendMode(source,oldBlend);
        valid_=success && restored;
        return valid_;
    }
    bool draw(SDL_Renderer* renderer, Uint8 opacity=255) {
        if (!valid_ || !blurred_) return false;
        SDL_SetTextureBlendMode(blurred_,opacity==255?SDL_BLENDMODE_NONE:SDL_BLENDMODE_BLEND);
        SDL_SetTextureAlphaMod(blurred_,opacity);
        const bool ok=SDL_RenderTexture(renderer,blurred_,static_cast<const SDL_FRect*>(nullptr),static_cast<const SDL_FRect*>(nullptr));
        SDL_SetTextureAlphaMod(blurred_,255);
        return ok;
    }
};
