#include "SilentLoadingScreen.h"
#include "IosAppSleep.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
void CancelNativeTextOverlay(SDL_Renderer*) {}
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
    // Draw a synthetic atlas cell using the same nine-grid path as the
    // original generic button. The center stretches but the six-pixel
    // dark border does not, and texture state must not leak to other sprites.
    auto* atlasSurface=SDL_CreateSurface(24,24,SDL_PIXELFORMAT_RGBA8888);
    assert(atlasSurface);
    SDL_FillSurfaceRect(atlasSurface,nullptr,SDL_MapSurfaceRGBA(atlasSurface,24,24,24,255));
    SDL_Rect face{6,6,12,12};
    SDL_FillSurfaceRect(atlasSurface,&face,SDL_MapSurfaceRGBA(atlasSurface,119,119,119,255));
    auto* atlas=SDL_CreateTextureFromSurface(renderer,atlasSurface);
    SDL_DestroySurface(atlasSurface);
    assert(atlas);
    SDL_SetTextureScaleMode(atlas,SDL_SCALEMODE_NEAREST);
    SDL_SetTextureColorMod(atlas,21,42,63);
    SDL_SetTextureAlphaMod(atlas,123);
    SDL_SetTextureBlendMode(atlas,SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer,0,0,0,255);SDL_RenderClear(renderer);
    const UnifiedMenu::ButtonArtwork art{atlas,{0,0,24,24},UnifiedMenu::ButtonShape::Row};
    assert(UnifiedMenu::drawButtonArtwork(renderer,SDL_FRect{10,10,180,40},art,
        SDL_Color{255,255,255,255},255));
    SDL_GetTextureColorMod(atlas,&r,&g,&b);
    assert(r==21&&g==42&&b==63);
    SDL_GetTextureAlphaMod(atlas,&a);assert(a==123);
    SDL_BlendMode restoredBlend{};SDL_GetTextureBlendMode(atlas,&restoredBlend);
    assert(restoredBlend==SDL_BLENDMODE_NONE);
    output=SDL_RenderReadPixels(renderer,nullptr);assert(output);
    Uint8 edgeR=0,centerR=0;
    assert(SDL_ReadSurfacePixel(output,12,30,&edgeR,&g,&b,&a));
    assert(SDL_ReadSurfacePixel(output,17,30,&centerR,&g,&b,&a));
    assert(edgeR<50&&centerR>90); // border remains 6 px in a 180px row
    SDL_DestroySurface(output);
    using UnifiedMenu::ButtonShape;
    for(const auto shape:{ButtonShape::Title,ButtonShape::Pause}) {
        UnifiedMenu::button(renderer,SDL_Rect{20,60,48,48},true,false,255,false,{atlas,{0,0,24,24},shape});
        // Missing textures must use the matching generic silhouette instead.
        UnifiedMenu::button(renderer,SDL_Rect{80,60,48,48},false,false,255,false,{nullptr,{},shape});
    }
    SDL_DestroyTexture(atlas);
    UnifiedMenu::setEnabled(false);
    SDL_DestroyTexture(target);SDL_DestroyRenderer(renderer);SDL_DestroySurface(surface);SDL_Quit();
}
