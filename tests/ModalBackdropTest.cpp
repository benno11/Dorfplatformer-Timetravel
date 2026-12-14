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
    }
    SDL_DestroyTexture(scene);
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    SDL_Quit();
    std::cout<<"Modal backdrop overload and rendering regression passed\n";
}
