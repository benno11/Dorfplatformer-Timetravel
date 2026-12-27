#pragma once
#include "GameSupport.h"
#include "ModalBackdrop.h"
#include <algorithm>

namespace SlimButtonSurface {
// Match the existing Slim UI atlas and keep bevels/corners intact on resize.
inline constexpr float border = 6.f;
inline constexpr Uint8 opacity = 242;
inline bool sprite(SDL_Renderer* renderer, SDL_Texture* texture, const Frame& frame,
                   const SDL_Rect& dst, float slice = 0.f) {
    if (!texture || dst.w <= 0 || dst.h <= 0) return false;
    if (slice <= 0.f || frame.rotated) {
        renderFrame(renderer, texture, frame, dst);
        return true;
    }
    const SDL_FRect src{float(frame.rect.x),float(frame.rect.y),float(frame.rect.w),float(frame.rect.h)};
    const SDL_FRect out{float(dst.x),float(dst.y),float(dst.w),float(dst.h)};
    const float scale=std::min(1.f,std::min(dst.w,dst.h)/(slice*2.f));
    return SDL_RenderTexture9Grid(renderer,texture,&src,slice,slice,slice,slice,scale,&out);
}

inline void draw(SDL_Renderer* renderer, SDL_Texture* texture, const Frame* frame,
                 const SDL_Rect& dst, SDL_Color fallback, const ModalBackdrop* backdrop = nullptr) {
    if (dst.w <= 0 || dst.h <= 0) return;
    if (backdrop && dst.w > 6 && dst.h > 6)
        backdrop->drawRegion(renderer,{float(dst.x+3),float(dst.y+3),float(dst.w-6),float(dst.h-6)});
    bool textured=false;
    if (texture && frame) {
        Uint8 previousAlpha=255;
        SDL_BlendMode previousBlend=SDL_BLENDMODE_BLEND;
        SDL_GetTextureAlphaMod(texture,&previousAlpha);
        SDL_GetTextureBlendMode(texture,&previousBlend);
        SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);
        SDL_SetTextureAlphaMod(texture,opacity);
        textured=sprite(renderer,texture,*frame,dst,border);
        SDL_SetTextureAlphaMod(texture,previousAlpha);
        SDL_SetTextureBlendMode(texture,previousBlend);
    }
    if (!textured) {
        SDL_BlendMode previousBlend=SDL_BLENDMODE_NONE;
        SDL_GetRenderDrawBlendMode(renderer,&previousBlend);
        SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer,fallback.r,fallback.g,fallback.b,opacity);
        SDL_RenderFillRect(renderer,&dst);
        SDL_SetRenderDrawBlendMode(renderer,previousBlend);
    }
}
}
