// Match the include order that exposed the SDL_RenderTexture overload conflict
// in the game's unity build.
#include "GameSupport.h"
#include "ModalBackdrop.h"
#include <iostream>
#include <cmath>
#include <stdexcept>
static void require(bool condition,const char* message) {
    if (!condition) throw std::runtime_error(message);
}
// An isolated bright line must fade smoothly in both directions. The old
// sparse kernel produced separated copies at 720p (four low-res texels apart).
static void checkNoGhosting() {
    auto* surface=SDL_CreateSurface(1280,720,SDL_PIXELFORMAT_RGBA32);
    require(surface!=nullptr,"Ghosting test surface allocation failed");
    auto* renderer=SDL_CreateSoftwareRenderer(surface);
    require(renderer!=nullptr,"Ghosting test renderer failed");
    auto* scene=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,1280,720);
    require(scene!=nullptr,"Ghosting test scene allocation failed");
    {
        ModalBackdrop backdrop;
        for(bool vertical:{false,true}) {
            require(SDL_SetRenderTarget(renderer,scene),"Ghosting scene target failed");
            SDL_SetRenderDrawColor(renderer,0,0,0,255);
            require(SDL_RenderClear(renderer),"Ghosting scene clear failed");
            SDL_SetRenderDrawColor(renderer,255,255,255,255);
            const SDL_FRect stripe=vertical?SDL_FRect{640,0,4,720}:SDL_FRect{0,360,1280,4};
            require(SDL_RenderFillRect(renderer,&stripe),"Ghosting stripe draw failed");
            require(backdrop.capture(renderer,scene),"Ghosting capture failed");
            require(SDL_SetRenderTarget(renderer,nullptr) && backdrop.draw(renderer) && SDL_RenderPresent(renderer),"Ghosting presentation failed");
            auto intensity=[&](int offset) {
                Uint8 r=0,g=0,b=0,a=0;
                require(SDL_ReadSurfacePixel(surface,vertical?642+offset:320,vertical?180:362+offset,&r,&g,&b,&a),"Ghosting pixel read failed");
                return int(r);
            };
            const int center=intensity(0);
            require(center>=20,"Blur lost the central line");
            for(int direction:{-1,1}) {
                int previous=center;
                require(intensity(direction*4)>=10,"Blur has a gap next to the central line");
                for(int distance=4;distance<=48;distance+=4) {
                    const int value=intensity(direction*distance);
                    require(value<=previous+5,"Blur contains a detached ghost outline");
                    previous=value;
                }
            }
        }
    }
    SDL_DestroyTexture(scene);
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
}
int main() {
    require(SDL_Init(0),"SDL initialization failed");
    auto* surface=SDL_CreateSurface(128,96,SDL_PIXELFORMAT_RGBA32);
    require(surface!=nullptr,"Surface allocation failed");
    auto* renderer=SDL_CreateSoftwareRenderer(surface);
    require(renderer!=nullptr,"Software renderer creation failed");
    auto* scene=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,128,96);
    require(scene!=nullptr,"Scene allocation failed");
    require(SDL_SetRenderTarget(renderer,scene),"Scene target failed");
    SDL_SetRenderDrawColor(renderer,180,90,45,255);
    require(SDL_RenderClear(renderer),"Scene clear failed");
    {
        ModalBackdrop backdrop;
        require(backdrop.capture(renderer,scene),"Backdrop capture failed");
        require(SDL_GetRenderTarget(renderer)==scene,"Capture did not restore scene target");
        require(SDL_SetRenderTarget(renderer,nullptr),"Output target failed");
        require(backdrop.draw(renderer),"Backdrop draw failed");
        require(SDL_RenderPresent(renderer),"Backdrop presentation failed");
        Uint8 r=0,g=0,b=0,a=0;
        require(SDL_ReadSurfacePixel(surface,64,48,&r,&g,&b,&a),"Backdrop pixel read failed");
        require(std::abs(int(r)-180)<=4 && std::abs(int(g)-90)<=4 && std::abs(int(b)-45)<=4,"Uniform background color changed during blur");
        require(SDL_SetRenderTarget(renderer,scene),"Scene target failed");
        SDL_SetRenderDrawColor(renderer,255,0,0,255);SDL_RenderClear(renderer);
        SDL_SetRenderDrawColor(renderer,0,0,255,255);
        const SDL_FRect right{64,0,64,96};
        require(SDL_RenderFillRect(renderer,&right),"Two-color scene failed");
        require(backdrop.capture(renderer,scene),"Color blur capture failed");
        require(SDL_SetRenderTarget(renderer,nullptr) && backdrop.draw(renderer) && SDL_RenderPresent(renderer),"Color blur presentation failed");
        for(int x:{56,60,64,68,72}) {
            require(SDL_ReadSurfacePixel(surface,x,48,&r,&g,&b,&a),"Transition pixel read failed");
            require(r>5 && b>5 && int(r)+int(b)>=245,"Blur must blend adjacent colors, not pixelate");
        }
        require(SDL_ReadSurfacePixel(surface,0,48,&r,&g,&b,&a) && r>=250 && b<=4,"Blur darkened the image edge");

        // SlimMenu buttons sample only their own area, even when their
        // layout is scaled. The single-pass blur blends nearby pixels.
        require(backdrop.capture(renderer,scene,ModalBackdrop::Profile::SlimButtons),"Button blur capture failed");
        require(SDL_SetRenderTarget(renderer,nullptr),"Button output target failed");
        SDL_SetRenderDrawColor(renderer,0,255,0,255);
        require(SDL_RenderClear(renderer),"Button output clear failed");
        require(SDL_SetRenderScale(renderer,2,2),"Set scaled button layout");
        require(backdrop.drawRegion(renderer,{24,14,16,20}),"Button blur draw failed");
        require(SDL_SetRenderScale(renderer,1,1) && SDL_RenderPresent(renderer),"Button blur presentation failed");
        require(SDL_ReadSurfacePixel(surface,64,48,&r,&g,&b,&a) && r>15 && b>15 && g<5,
                "Button blur must sample the scene at the correct scale");
        require(SDL_ReadSurfacePixel(surface,46,48,&r,&g,&b,&a) && r<5 && b<5 && g>=250,
                "Button blur must remain inside the button bounds");

        // Flashing-player blur is local, with texture UVs matching the scene
        // even at gameplay zoom. Outside the feathered area nothing changes.
        require(backdrop.capture(renderer,scene,ModalBackdrop::Profile::TouchControls),"Local blur capture failed");
        require(SDL_SetRenderTarget(renderer,nullptr),"Local output target failed");
        SDL_SetRenderDrawColor(renderer,0,255,0,255);
        require(SDL_RenderClear(renderer),"Local output clear failed");
        require(SDL_SetRenderScale(renderer,2,2),"Set gameplay zoom for local blur");
        require(backdrop.drawFeatheredRegion(renderer,{24,14,16,20},1.0f),"Local blur draw failed");
        require(SDL_SetRenderScale(renderer,1,1) && SDL_RenderPresent(renderer),"Local blur presentation failed");
        require(SDL_ReadSurfacePixel(surface,64,48,&r,&g,&b,&a) && r>15 && b>15 && g<40,
                "Local blur must sample the world behind the player at the correct zoom");
        require(SDL_ReadSurfacePixel(surface,5,5,&r,&g,&b,&a) && r<5 && b<5 && g>=250,
                "Local blur must not affect pixels outside the feathered region");
        require(SDL_ReadSurfacePixel(surface,93,48,&r,&g,&b,&a) && g>20 && g<250,
                "Local blur must blend smoothly at the outer edge");
    }
    SDL_DestroyTexture(scene);
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    checkNoGhosting();
    SDL_Quit();
    std::cout<<"Modal backdrop overload and rendering regression passed\n";
}
