#pragma once
#include "GameSupport.h"
#include <cmath>

// A tile pass owns sampling and scale until it ends. Keep draw order intact
// (including rotated atlas frames), but avoid changing SDL state for every tile.
// Do not change the renderer target, clip, scale or texture mods inside a pass.
class TileRenderPass {
    SDL_Renderer* renderer_;
    SDL_Texture* texture_ = nullptr;
    float sx_ = 1, sy_ = 1, tw_ = 0, th_ = 0;
    SDL_ScaleMode previous_ = SDL_SCALEMODE_NEAREST;
    SDL_FColor color_{1,1,1,1};
    SDL_Rect clip_{};
    bool valid_ = false, viewport_ = false, clipped_ = false, physical_ = false;

    void restoreTexture() {
        if (texture_ && previous_ != SDL_SCALEMODE_NEAREST)
            SDL_SetTextureScaleMode(texture_, previous_);
    }
    void usePhysicalScale(bool physical) {
        if (physical_ == physical) return;
        physical_ = physical;
        if (sx_ == 1 && sy_ == 1) return;
        SDL_SetRenderScale(renderer_, physical ? 1 : sx_, physical ? 1 : sy_);
        if (!clipped_) return;
        if (!physical) {
            SDL_SetRenderClipRect(renderer_, &clip_);
            return;
        }
        const int x = (int)std::floor(clip_.x*sx_), y = (int)std::floor(clip_.y*sy_);
        const SDL_Rect clip{x, y, (int)std::ceil((clip_.x+clip_.w)*sx_)-x,
                                (int)std::ceil((clip_.y+clip_.h)*sy_)-y};
        SDL_SetRenderClipRect(renderer_, &clip);
    }
    bool useTexture(SDL_Texture* texture) {
        if (!texture) return false;
        if (texture == texture_) return true;
        restoreTexture();
        texture_ = nullptr;
        if (!SDL_GetTextureSize(texture, &tw_, &th_) || tw_ <= 0 || th_ <= 0) return false;
        texture_ = texture;
        previous_ = SDL_SCALEMODE_NEAREST;
        SDL_GetTextureScaleMode(texture_, &previous_);
        if (previous_ != SDL_SCALEMODE_NEAREST)
            SDL_SetTextureScaleMode(texture_, SDL_SCALEMODE_NEAREST);
        Uint8 r=255, g=255, b=255, a=255;
        SDL_GetTextureColorMod(texture_, &r, &g, &b);
        SDL_GetTextureAlphaMod(texture_, &a);
        color_ = {r/255.0f,g/255.0f,b/255.0f,a/255.0f};
        return true;
    }
public:
    explicit TileRenderPass(SDL_Renderer* renderer) : renderer_(renderer) {
        valid_ = renderer && SDL_GetRenderScale(renderer, &sx_, &sy_) && sx_ > 0 && sy_ > 0;
        if (!valid_) return;
        viewport_ = SDL_RenderViewportSet(renderer);
        clipped_ = SDL_RenderClipEnabled(renderer);
        if (clipped_) SDL_GetRenderClipRect(renderer, &clip_);
    }
    TileRenderPass(const TileRenderPass&) = delete;
    TileRenderPass& operator=(const TileRenderPass&) = delete;
    ~TileRenderPass() {
        usePhysicalScale(false);
        restoreTexture();
    }

    void draw(SDL_Texture* texture, const Frame& frame, const SDL_FRect& dst) {
        if (!valid_ || !useTexture(texture)) return;
        if (!frame.rotated && !viewport_) {
            // Round shared edges in physical pixels to avoid fractional zoom seams.
            usePhysicalScale(true);
            const SDL_FRect source{(float)frame.rect.x,(float)frame.rect.y,(float)frame.rect.w,(float)frame.rect.h};
            const float x0=std::round(dst.x*sx_), y0=std::round(dst.y*sy_);
            const float x1=std::round((dst.x+dst.w)*sx_), y1=std::round((dst.y+dst.h)*sy_);
            const SDL_FRect target{x0,y0,x1-x0,y1-y0};
            SDL_RenderTexture(renderer_, texture_, &source, &target);
            return;
        }

        // Rotated frames and explicit viewports use the original geometry path.
        usePhysicalScale(false);
        const float left=(std::floor(dst.x*sx_)-0.01f)/sx_, right=(std::ceil((dst.x+dst.w)*sx_)+0.01f)/sx_;
        const float top=(std::floor(dst.y*sy_)-0.01f)/sy_, bottom=(std::ceil((dst.y+dst.h)*sy_)+0.01f)/sy_;
        const float u0=(frame.rect.x+0.5f)/tw_, v0=(frame.rect.y+0.5f)/th_;
        const float u1=(frame.rect.x+frame.rect.w-0.5f)/tw_, v1=(frame.rect.y+frame.rect.h-0.5f)/th_;
        SDL_FPoint uv[4]={{u0,v0},{u1,v0},{u1,v1},{u0,v1}};
        if (frame.rotated) { uv[1]={u0,v1}; uv[2]={u1,v1}; uv[3]={u1,v0}; }
        const SDL_Vertex vertices[]={{{left,top},color_,uv[0]},{{right,top},color_,uv[1]},
                                    {{right,bottom},color_,uv[2]},{{left,bottom},color_,uv[3]}};
        const int indices[]={0,1,2,2,3,0};
        SDL_RenderGeometry(renderer_,texture_,vertices,4,indices,6);
    }
};

inline void renderTileFrame(SDL_Renderer* renderer, SDL_Texture* texture, const Frame& frame, const SDL_FRect& dst) {
    TileRenderPass pass(renderer);
    pass.draw(texture, frame, dst);
}
