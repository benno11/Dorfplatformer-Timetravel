#pragma once
#include <SDL3/SDL.h>
#include "GraphicsEffects.h"
#include <algorithm>
#include <array>
#include <cmath>

// Repeated separable five-tap binomial blur with contiguous texel samples.
// Reduced-resolution ping-pong targets keep the convolution inexpensive. No readback,
// pixelation shader or renderer-specific shader is required.
class ModalBackdrop {
    SDL_Texture* scratch_ = nullptr;
    SDL_Texture* blurred_ = nullptr;
    SDL_Texture* original_ = nullptr; // Only retained by dialogs that must redraw a clean scene.
    bool originalValid_ = false;
    int w_ = 0, h_ = 0, divisor_ = 0;
    bool valid_ = false;
    static bool target(SDL_Renderer* renderer, SDL_Texture* texture) {
        if(!SDL_SetRenderTarget(renderer,texture))return false;
        return SDL_SetRenderLogicalPresentation(renderer,0,0,SDL_LOGICAL_PRESENTATION_DISABLED) &&
            SDL_SetRenderScale(renderer,1,1) && SDL_SetRenderViewport(renderer,nullptr) &&
            SDL_SetRenderClipRect(renderer,nullptr);
    }
    // Draw the shifted sample and extend the edge pixel into the uncovered
    // strip. Clamped boundaries avoid black borders and keep uniform colors.
    static bool sample(SDL_Renderer* renderer,SDL_Texture* texture,float w,float h,float shift,bool horizontal) {
        SDL_FRect dst{horizontal?shift:0.0f,horizontal?0.0f:shift,w,h};
        if(!SDL_RenderTexture(renderer,texture,static_cast<const SDL_FRect*>(nullptr),&dst))return false;
        if(shift==0)return true;
        SDL_FRect src{0,0,w,h}, edge{0,0,w,h};
        if(horizontal) {
            src.x=shift>0?0.0f:w-1;src.w=1;
            edge.x=shift>0?0.0f:w+shift;edge.w=std::abs(shift);
        } else {
            src.y=shift>0?0.0f:h-1;src.h=1;
            edge.y=shift>0?0.0f:h+shift;edge.h=std::abs(shift);
        }
        return SDL_RenderTexture(renderer,texture,&src,&edge);
    }
    static bool blendPass(SDL_Renderer* renderer,SDL_Texture* from,SDL_Texture* to,bool horizontal) {
        if(!target(renderer,to))return false;
        float w=0,h=0;
        if(!SDL_GetTextureSize(from,&w,&h))return false;
        // Sequential normalized alpha weights implement [1,4,6,4,1]/16.
        // The first sample fully covers the target; subsequent samples blend
        // over it, so no transparent clears or dark edge pixels are introduced.
        constexpr std::array<Uint8,5> weights{255,204,139,68,16};
        bool ok=true;
        for(int i=0;i<5 && ok;++i) {
            const float limit=std::max(0.0f,(horizontal?w:h)-1.0f);
            const float shift=std::clamp(float(i-2),-limit,limit);
            ok=SDL_SetTextureBlendMode(from,i==0?SDL_BLENDMODE_NONE:SDL_BLENDMODE_BLEND) &&
               SDL_SetTextureAlphaMod(from,weights[i]) &&
               sample(renderer,from,w,h,shift,horizontal);
        }
        SDL_SetTextureAlphaMod(from,255);
        SDL_SetTextureBlendMode(from,SDL_BLENDMODE_NONE);
        return ok;
    }
public:
    enum class Profile { Modal, TouchControls, SlimButtons, GlassButtons };
    ModalBackdrop() = default;
    ModalBackdrop(const ModalBackdrop&) = delete;
    ModalBackdrop& operator=(const ModalBackdrop&) = delete;
    ~ModalBackdrop() { reset(); }
    void reset() {
        if(scratch_)SDL_DestroyTexture(scratch_);
        if(blurred_)SDL_DestroyTexture(blurred_);
        if(original_)SDL_DestroyTexture(original_);
        scratch_=blurred_=original_=nullptr;w_=h_=divisor_=0;valid_=originalValid_=false;
    }
    bool capture(SDL_Renderer* renderer,SDL_Texture* source,Profile profile=Profile::Modal,bool retainOriginal=false) {
        valid_=originalValid_=false;
        float w=0,h=0;
        if(!renderer||!source||!SDL_GetTextureSize(source,&w,&h)||w<1||h<1)return false;
        const bool blur=GraphicsEffects::blurEnabled();
        // Keep modal/sheet backgrounds intact even if blur is switched off
        // while a submenu is open. Pure button/player/endpoint effects need no capture.
        retainOriginal=retainOriginal||profile==Profile::Modal;
        if(!blur&&!retainOriginal){reset();return false;}
        const int divisor=profile==Profile::TouchControls?8:4;
        if(w_!=(int)w||h_!=(int)h||divisor_!=divisor) {
            reset();w_=(int)w;h_=(int)h;divisor_=divisor;
        }
        if(!blur) {
            if(scratch_)SDL_DestroyTexture(scratch_);
            if(blurred_)SDL_DestroyTexture(blurred_);
            scratch_=blurred_=nullptr;
        } else if(!scratch_||!blurred_) {
            if(scratch_)SDL_DestroyTexture(scratch_);
            if(blurred_)SDL_DestroyTexture(blurred_);
            const int bw=std::max(1,(w_+divisor-1)/divisor),bh=std::max(1,(h_+divisor-1)/divisor);
            scratch_=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,bw,bh);
            blurred_=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,bw,bh);
            if(!scratch_||!blurred_){reset();return false;}
            SDL_SetTextureScaleMode(scratch_,SDL_SCALEMODE_LINEAR);
            SDL_SetTextureScaleMode(blurred_,SDL_SCALEMODE_LINEAR);
        }
        if(retainOriginal && !original_) {
            original_=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,w_,h_);
            if(original_)SDL_SetTextureBlendMode(original_,SDL_BLENDMODE_NONE);
        }
        auto* oldTarget=SDL_GetRenderTarget(renderer);
        const bool viewportSet=SDL_RenderViewportSet(renderer),clipped=SDL_RenderClipEnabled(renderer);
        SDL_Rect viewport{},clip{};
        SDL_GetRenderViewport(renderer,&viewport);SDL_GetRenderClipRect(renderer,&clip);
        float sx=1,sy=1;SDL_GetRenderScale(renderer,&sx,&sy);
        int logicalW=0,logicalH=0;SDL_RendererLogicalPresentation presentation{};
        SDL_GetRenderLogicalPresentation(renderer,&logicalW,&logicalH,&presentation);
        SDL_ScaleMode oldScale=SDL_SCALEMODE_NEAREST;
        SDL_BlendMode oldBlend=SDL_BLENDMODE_NONE;
        Uint8 oldAlpha=255;
        SDL_GetTextureScaleMode(source,&oldScale);
        SDL_GetTextureBlendMode(source,&oldBlend);
        SDL_GetTextureAlphaMod(source,&oldAlpha);
        SDL_SetTextureScaleMode(source,SDL_SCALEMODE_LINEAR);
        SDL_SetTextureBlendMode(source,SDL_BLENDMODE_NONE);
        SDL_SetTextureAlphaMod(source,255);
        // Never widen the tap spacing: skipping texels makes high-contrast
        // text and borders appear as detached ghost copies. Repeated contiguous
        // passes grow a dense Gaussian-like kernel instead.
        const int passes=profile==Profile::GlassButtons?2:profile!=Profile::Modal?1:
            std::clamp(int(std::ceil(std::min(w,h)/180.0f))-1,3,7);
        if(retainOriginal && original_)
            originalValid_=target(renderer,original_) && SDL_RenderTexture(renderer,source,static_cast<const SDL_FRect*>(nullptr),static_cast<const SDL_FRect*>(nullptr));
        bool success=blur && target(renderer,blurred_) &&
            SDL_RenderTexture(renderer,source,static_cast<const SDL_FRect*>(nullptr),static_cast<const SDL_FRect*>(nullptr));
        for(int pass=0;pass<passes && success;++pass) {
            success=blendPass(renderer,blurred_,scratch_,true) &&
                blendPass(renderer,scratch_,blurred_,false);
        }
        const bool restored=SDL_SetRenderTarget(renderer,oldTarget);
        if(restored) {
            SDL_SetRenderLogicalPresentation(renderer,logicalW,logicalH,presentation);
            SDL_SetRenderScale(renderer,sx,sy);
            SDL_SetRenderViewport(renderer,viewportSet?&viewport:nullptr);
            SDL_SetRenderClipRect(renderer,clipped?&clip:nullptr);
        }
        SDL_SetTextureScaleMode(source,oldScale);
        SDL_SetTextureBlendMode(source,oldBlend);
        SDL_SetTextureAlphaMod(source,oldAlpha);
        originalValid_=originalValid_&&restored;
        valid_=success&&restored;
        return blur?valid_:originalValid_;
    }
    // For standalone dialogs whose caller is already presenting to the
    // window, capture once on entry; never read back each UI frame.
    bool captureCurrent(SDL_Renderer* renderer,Profile profile=Profile::Modal,bool retainOriginal=false) {
        if(!GraphicsEffects::blurEnabled()&&!retainOriginal&&profile!=Profile::Modal){reset();return false;}
        if(auto* source=SDL_GetRenderTarget(renderer))return capture(renderer,source,profile,retainOriginal);
        auto* surface=SDL_RenderReadPixels(renderer,nullptr);
        if(!surface)return false;
        auto* texture=SDL_CreateTextureFromSurface(renderer,surface);
        SDL_DestroySurface(surface);
        if(!texture)return false;
        const bool ok=capture(renderer,texture,profile,retainOriginal);
        SDL_DestroyTexture(texture);
        return ok;
    }
    bool drawOriginal(SDL_Renderer* renderer) const {
        return originalValid_ && original_ && renderer &&
            SDL_RenderTexture(renderer,original_,static_cast<const SDL_FRect*>(nullptr),static_cast<const SDL_FRect*>(nullptr));
    }
    SDL_Texture* texture() const {
        return GraphicsEffects::blurEnabled()&&valid_?blurred_:originalValid_?original_:nullptr;
    }
    int sourceWidth() const { return w_; }
    int sourceHeight() const { return h_; }
    // Sample a rectangular area of the captured scene in menu layout coordinates.
    // The target has a full viewport, and its layout scale can differ from the
    // scene's physical pixel dimensions.
    bool drawRegion(SDL_Renderer* renderer, const SDL_FRect& bounds, Uint8 opacity=255, bool fitOutput=false) const {
        if (!GraphicsEffects::blurEnabled() || !valid_ || !blurred_ || !renderer || !opacity || bounds.w<=0 || bounds.h<=0) return false;
        float sx=1, sy=1, bw=0, bh=0;
        if (!SDL_GetRenderScale(renderer,&sx,&sy) || sx<=0 || sy<=0 ||
            !SDL_GetTextureSize(blurred_,&bw,&bh)) return false;
        int outputW=w_,outputH=h_;
        if(fitOutput && !SDL_GetCurrentRenderOutputSize(renderer,&outputW,&outputH))return false;
        const float canvasW=outputW/sx,canvasH=outputH/sy;
        const float x=std::clamp(bounds.x,0.f,canvasW), y=std::clamp(bounds.y,0.f,canvasH);
        const float right=std::clamp(bounds.x+bounds.w,0.f,canvasW);
        const float bottom=std::clamp(bounds.y+bounds.h,0.f,canvasH);
        if (right<=x || bottom<=y) return false;
        const SDL_FRect dst{x,y,right-x,bottom-y};
        const SDL_FRect src{x*bw/canvasW,y*bh/canvasH,dst.w*bw/canvasW,dst.h*bh/canvasH};
        SDL_BlendMode previousBlend=SDL_BLENDMODE_NONE;
        Uint8 previousAlpha=255;
        SDL_GetTextureBlendMode(blurred_,&previousBlend);
        SDL_GetTextureAlphaMod(blurred_,&previousAlpha);
        const bool ok=SDL_SetTextureBlendMode(blurred_,SDL_BLENDMODE_BLEND) &&
            SDL_SetTextureAlphaMod(blurred_,opacity) && SDL_RenderTexture(renderer,blurred_,&src,&dst);
        SDL_SetTextureAlphaMod(blurred_,previousAlpha);
        SDL_SetTextureBlendMode(blurred_,previousBlend);
        return ok;
    }

    // Sample the cached backdrop through caller-supplied geometry. Position
    // and UV stay aligned with the full logical output at any menu UI scale.
    // The caller supplies a disposable vertex array; its appearance mesh is
    // unchanged and the current renderer target, clip and scale are preserved.
    bool drawMaskedGeometry(SDL_Renderer* renderer, SDL_Vertex* vertices, int count,
                            const int* indices, int indexCount, Uint8 opacity=255) const {
        if (!GraphicsEffects::blurEnabled() || !valid_ || !blurred_ || !renderer || !vertices || count<3 ||
            !indices || indexCount<3 || !opacity) return false;
        float sx=1,sy=1;
        int outputW=0,outputH=0;
        if(!SDL_GetRenderScale(renderer,&sx,&sy) || sx<=0 || sy<=0 ||
            !SDL_GetCurrentRenderOutputSize(renderer,&outputW,&outputH) ||
            outputW<=0 || outputH<=0) return false;
        const float canvasW=outputW/sx,canvasH=outputH/sy;
        for(int i=0;i<count;++i) {
            auto& v=vertices[i];
            v.position.x=std::clamp(v.position.x,0.f,canvasW);
            v.position.y=std::clamp(v.position.y,0.f,canvasH);
            v.tex_coord={v.position.x/canvasW,v.position.y/canvasH};
            v.color={1,1,1,opacity/255.f};
        }
        SDL_BlendMode previousBlend=SDL_BLENDMODE_NONE;
        if(!SDL_GetTextureBlendMode(blurred_,&previousBlend) ||
           !SDL_SetTextureBlendMode(blurred_,SDL_BLENDMODE_BLEND))return false;
        const bool ok=SDL_RenderGeometry(renderer,blurred_,vertices,count,indices,indexCount);
        SDL_SetTextureBlendMode(blurred_,previousBlend);
        return ok;
    }

    // Composite the captured background through a feathered ellipse behind a
    // translucent sprite. Bounds and geometry use the current render scale;
    // UVs sample the same physical scene pixels, not a stretched blur patch.
    bool drawFeatheredRegion(SDL_Renderer* renderer, const SDL_FRect& bounds, float strength) {
        if (!GraphicsEffects::blurEnabled() || !valid_ || !blurred_ || !renderer || !(strength > 0) ||
            !(bounds.w > 0) || !(bounds.h > 0)) return false;
        float sx = 1, sy = 1;
        if (!SDL_GetRenderScale(renderer, &sx, &sy) || sx <= 0 || sy <= 0) return false;
        const float canvasW = w_ / sx, canvasH = h_ / sy;
        const float cx = bounds.x + bounds.w * .5f, cy = bounds.y + bounds.h * .5f;
        const float rx = bounds.w * .72f + 6.f, ry = bounds.h * .72f + 6.f;
        if (cx + rx <= 0 || cy + ry <= 0 || cx - rx >= canvasW || cy - ry >= canvasH) return false;
        strength = std::clamp(strength, 0.f, 1.f);
        constexpr int segments = 32;
        constexpr float tau = 6.28318530718f, inner = .64f;
        std::array<SDL_Vertex, 1 + 2 * segments> vertices{};
        std::array<int, 9 * segments> indices{};
        auto put = [&](int index, float x, float y, float alpha) {
            // Clamp the geometry and its UVs together so clipped screen edges
            // still sample the original scene at the correct coordinates.
            x = std::clamp(x, 0.f, canvasW);
            y = std::clamp(y, 0.f, canvasH);
            vertices[index] = {{x,y}, {1,1,1,alpha}, {x / canvasW,y / canvasH}};
        };
        put(0, cx, cy, strength);
        for (int i = 0; i < segments; ++i) {
            const float angle = tau * i / segments;
            const float x = std::cos(angle) * rx, y = std::sin(angle) * ry;
            const int a = 1 + i, b = 1 + (i + 1) % segments;
            put(a, cx + x * inner, cy + y * inner, strength);
            put(a + segments, cx + x, cy + y, 0);
            const int offset = i * 9;
            indices[offset] = 0; indices[offset+1] = a; indices[offset+2] = b;
            indices[offset+3] = a; indices[offset+4] = a+segments; indices[offset+5] = b+segments;
            indices[offset+6] = a; indices[offset+7] = b+segments; indices[offset+8] = b;
        }
        SDL_BlendMode previousBlend = SDL_BLENDMODE_NONE;
        SDL_GetTextureBlendMode(blurred_, &previousBlend);
        if (!SDL_SetTextureBlendMode(blurred_, SDL_BLENDMODE_BLEND)) return false;
        const bool ok = SDL_RenderGeometry(renderer, blurred_, vertices.data(), int(vertices.size()),
            indices.data(), int(indices.size()));
        SDL_SetTextureBlendMode(blurred_, previousBlend);
        return ok;
    }

    bool draw(SDL_Renderer* renderer,Uint8 opacity=255) {
        auto* frame=texture();
        if(!frame)return false;
        SDL_SetTextureBlendMode(frame,opacity==255?SDL_BLENDMODE_NONE:SDL_BLENDMODE_BLEND);
        SDL_SetTextureAlphaMod(frame,opacity);
        const bool ok=SDL_RenderTexture(renderer,frame,static_cast<const SDL_FRect*>(nullptr),static_cast<const SDL_FRect*>(nullptr));
        SDL_SetTextureAlphaMod(frame,255);
        SDL_SetTextureBlendMode(frame,SDL_BLENDMODE_NONE);
        return ok;
    }
};
