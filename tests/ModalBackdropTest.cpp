// Match the include order that exposed the SDL_RenderTexture overload conflict
// in the game's unity build.
#include "GameSupport.h"
#include "ModalBackdrop.h"
#include <iostream>
#include <stdexcept>
static void require(bool condition,const char* message) {
    if (!condition) throw std::runtime_error(message);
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
        require(r==180 && g==90 && b==45,"Uniform background color changed during blur");
    }
    SDL_DestroyTexture(scene);
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    SDL_Quit();
    std::cout<<"Modal backdrop overload and rendering regression passed\n";
}
