#include "SilentLoadingScreen.h"
#include "IosAppSleep.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
void CancelNativeTextOverlay(SDL_Renderer*) {}
static float textMultiplier=1.f;
void SetTextScaleMultiplier(float value) {textMultiplier=value;}
float GetTextScaleMultiplier() {return textMultiplier;}
int MeasureTextHeight(int scale) {return scale*10;}
int MeasureTextWidth(int scale, const std::string& text) { return scale * 6 * static_cast<int>(text.size()); }
void DrawGameText(SDL_Renderer* renderer, int x, int y, int scale, const std::string& text) {
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    const SDL_FRect rect{(float)x,(float)y,(float)MeasureTextWidth(scale,text),(float)scale*10};
    SDL_RenderFillRect(renderer, &rect);
}
int main() {
    assert(SDL_Init(0));
    auto* surface = SDL_CreateSurface(320,180,SDL_PIXELFORMAT_RGBA8888);
    auto* renderer = SDL_CreateSoftwareRenderer(surface);
    auto* target = SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,160,90);
    assert(renderer && target);
    SDL_SetRenderTarget(renderer,target);
    SDL_SetRenderScale(renderer,2,2);
    SDL_Rect viewport{2,3,60,30}, clip{1,1,20,10};
    SDL_SetRenderViewport(renderer,&viewport); SDL_SetRenderClipRect(renderer,&clip);
    SDL_SetRenderDrawColor(renderer,1,2,3,4);
    int readyFrames = 0;
    IosAppSleep::ReadyHook ready([&] { ++readyFrames; });
    DrawSilentLoadingScreen(renderer,"Loading game...");
    assert(readyFrames == 0); // The loading frame cannot release its own mute.
    IosAppSleep::framePresented(); assert(readyFrames == 1);
    assert(SDL_GetRenderTarget(renderer)==target);
    float sx=0,sy=0; SDL_GetRenderScale(renderer,&sx,&sy); assert(sx==2&&sy==2);
    SDL_Rect restored{}; SDL_GetRenderViewport(renderer,&restored);
    assert(restored.x==viewport.x&&restored.y==viewport.y&&restored.w==viewport.w&&restored.h==viewport.h);
    SDL_GetRenderClipRect(renderer,&restored); assert(restored.x==clip.x&&restored.y==clip.y&&restored.w==clip.w&&restored.h==clip.h);
    Uint8 r,g,b,a; SDL_GetRenderDrawColor(renderer,&r,&g,&b,&a); assert(r==1&&g==2&&b==3&&a==4);
    SDL_SetRenderTarget(renderer,nullptr);
    auto* output=SDL_RenderReadPixels(renderer,nullptr); assert(output);
    assert(SDL_ReadSurfacePixel(output,0,0,&r,&g,&b,&a));assert(r==20&&g==26&&b==34);
    assert(SDL_ReadSurfacePixel(output,160,90,&r,&g,&b,&a));assert(r==255&&g==255&&b==255);
    SDL_DestroySurface(output);
    // The experimental progress screen uses the same silent presentation path.
    SDL_SetRenderTarget(renderer,target);
    SDL_SetRenderScale(renderer,2,2);
    SDL_SetRenderViewport(renderer,&viewport); SDL_SetRenderClipRect(renderer,&clip);
    SDL_SetRenderDrawColor(renderer,1,2,3,4);
    DrawSilentLoadingScreen(renderer,"Preparing game...",true,.7f,"Startup");
    assert(readyFrames==1);
    assert(SDL_GetRenderTarget(renderer)==target);
    SDL_GetRenderScale(renderer,&sx,&sy); assert(sx==2&&sy==2);
    SDL_GetRenderViewport(renderer,&restored);
    assert(restored.x==viewport.x&&restored.y==viewport.y&&restored.w==viewport.w&&restored.h==viewport.h);
    SDL_GetRenderClipRect(renderer,&restored);
    assert(restored.x==clip.x&&restored.y==clip.y&&restored.w==clip.w&&restored.h==clip.h);
    SDL_GetRenderDrawColor(renderer,&r,&g,&b,&a); assert(r==1&&g==2&&b==3&&a==4);
    SDL_SetRenderTarget(renderer,nullptr);
    output=SDL_RenderReadPixels(renderer,nullptr); assert(output);
    assert(SDL_ReadSurfacePixel(output,0,0,&r,&g,&b,&a)); assert(r==20&&g==26&&b==34);
    SDL_DestroySurface(output);
    // Feature 5 also skins the existing (non-Slim) loading screen. Check
    // renderer-state preservation and visible geometry on a software target.
    UnifiedMenu::setEnabled(true);
    SDL_SetRenderTarget(renderer,target);
    SDL_SetRenderScale(renderer,2,2);
    SDL_SetRenderViewport(renderer,&viewport); SDL_SetRenderClipRect(renderer,&clip);
    SDL_SetRenderDrawColor(renderer,1,2,3,4);
    DrawSilentLoadingScreen(renderer,"Loading game...",false,.5f);
    assert(SDL_GetRenderTarget(renderer)==target && readyFrames==1);
    SDL_GetRenderScale(renderer,&sx,&sy); assert(sx==2&&sy==2);
    SDL_GetRenderDrawColor(renderer,&r,&g,&b,&a); assert(r==1&&g==2&&b==3&&a==4);
    SDL_SetRenderTarget(renderer,nullptr);
    SDL_SetRenderScale(renderer,1,1);
    SDL_SetRenderViewport(renderer,nullptr);SDL_SetRenderClipRect(renderer,nullptr);
    SDL_SetRenderDrawColor(renderer,0,0,0,255);SDL_RenderClear(renderer);
    int icons=static_cast<int>(UnifiedMenu::Icon::Count);
    for(int i=0;i<icons;++i) {
        const SDL_Rect cell{(i%10)*32,(i/10)*32,32,32};
        UnifiedMenu::icon(renderer,static_cast<UnifiedMenu::Icon>(i),cell);
    }
    output=SDL_RenderReadPixels(renderer,nullptr);assert(output);
    for(int i=0;i<icons;++i) {
        bool visible=false;
        for(int y=(i/10)*32;y<(i/10+1)*32;++y) for(int x=(i%10)*32;x<(i%10+1)*32;++x) {
            assert(SDL_ReadSurfacePixel(output,x,y,&r,&g,&b,&a));
            visible|=(r||g||b);
        }
        assert(visible);
    }
    SDL_DestroySurface(output);
    // Exercise the new native glass button on a synthetic scene. It must
    // preserve rounded corners, sample the actual blur, retain scene color,
    // fade cleanly and avoid leaking renderer/texture state.
    {
        SDL_SetRenderTarget(renderer,target);
        SDL_SetRenderScale(renderer,1,1);
        SDL_SetRenderViewport(renderer,nullptr);SDL_SetRenderClipRect(renderer,nullptr);
        SDL_SetRenderDrawColor(renderer,180,30,20,255);SDL_RenderClear(renderer);
        SDL_SetRenderDrawColor(renderer,20,30,180,255);
        const SDL_FRect right{80,0,80,90};
        SDL_RenderFillRect(renderer,&right);
        ModalBackdrop blur;
        assert(blur.capture(renderer,target,ModalBackdrop::Profile::GlassButtons));
        assert(blur.texture());
        SDL_SetTextureBlendMode(blur.texture(),SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(renderer,7,8,9,10);
        SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
        SDL_SetRenderScale(renderer,2,2);
        // 2x UI scaling: scene transition is at layout x=40, not x=80.
        {
            UnifiedMenu::ScopedSkin skin(renderer,&blur);
            UnifiedMenu::button(renderer,SDL_FRect{10,8,60,28});
        }
        SDL_GetRenderScale(renderer,&sx,&sy);assert(sx==2&&sy==2);
        SDL_GetRenderDrawColor(renderer,&r,&g,&b,&a);assert(r==7&&g==8&&b==9&&a==10);
        SDL_BlendMode blend{};SDL_GetRenderDrawBlendMode(renderer,&blend);assert(blend==SDL_BLENDMODE_NONE);
        SDL_GetTextureBlendMode(blur.texture(),&blend);assert(blend==SDL_BLENDMODE_NONE);
        SDL_SetRenderScale(renderer,1,1);
        output=SDL_RenderReadPixels(renderer,nullptr);assert(output);
        // Physical corner (20,16) is outside the rounded mask.
        assert(SDL_ReadSurfacePixel(output,20,16,&r,&g,&b,&a));assert(r==180&&g==30&&b==20);
        Uint8 leftR=0,leftB=0,rightR=0,rightB=0,mixedR=0,mixedB=0;
        assert(SDL_ReadSurfacePixel(output,42,44,&leftR,&g,&leftB,&a));
        assert(SDL_ReadSurfacePixel(output,118,44,&rightR,&g,&rightB,&a));
        assert(leftR>leftB&&rightB>rightR);
        assert(SDL_ReadSurfacePixel(output,79,44,&mixedR,&g,&mixedB,&a));
        assert(mixedR>45&&mixedB>45); // red/blue boundary is softened by the true blur
        SDL_DestroySurface(output);

        SDL_SetRenderDrawColor(renderer,12,34,56,255);SDL_RenderClear(renderer);
        {
            UnifiedMenu::ScopedSkin skin(renderer,&blur);
            UnifiedMenu::button(renderer,SDL_FRect{20,16,120,56},false,false,0);
        }
        output=SDL_RenderReadPixels(renderer,nullptr);assert(output);
        assert(SDL_ReadSurfacePixel(output,80,44,&r,&g,&b,&a));assert(r==12&&g==34&&b==56);
        SDL_DestroySurface(output);
        // Missing blur targets still draw a readable rounded control.
        UnifiedMenu::button(renderer,SDL_FRect{20,16,120,56},true,false);
        output=SDL_RenderReadPixels(renderer,nullptr);assert(output);
        assert(SDL_ReadSurfacePixel(output,20,16,&r,&g,&b,&a));assert(r==12&&g==34&&b==56);
        assert(SDL_ReadSurfacePixel(output,80,44,&r,&g,&b,&a));assert(r!=12||g!=34||b!=56);
        SDL_DestroySurface(output);
        SDL_SetRenderTarget(renderer,nullptr);
    }
    UnifiedMenu::setEnabled(false);
    SDL_DestroyTexture(target);SDL_DestroyRenderer(renderer);SDL_DestroySurface(surface);SDL_Quit();
}
