#include "UnifiedMenuStyle.h"
#include <array>
#include <cstdlib>
#include <iostream>

static void check(bool result,const char* message) {
    if(!result) { std::cerr<<message<<": "<<SDL_GetError()<<"\n"; std::exit(1); }
}
using Pixel=std::array<Uint8,4>;
static Pixel readPixel(SDL_Surface* surface,int x,int y) {
    Pixel p{};
    check(SDL_ReadSurfacePixel(surface,x,y,&p[0],&p[1],&p[2],&p[3]),"read pixel");
    return p;
}
int main() {
    SDL_Surface* surface=SDL_CreateSurface(64,64,SDL_PIXELFORMAT_RGBA8888);
    check(surface!=nullptr,"create surface");
    SDL_Renderer* renderer=SDL_CreateSoftwareRenderer(surface);
    check(renderer!=nullptr,"create software renderer");
    const Pixel background{70,120,190,255};
    SDL_SetRenderDrawColor(renderer,background[0],background[1],background[2],background[3]);
    SDL_RenderClear(renderer);
    UnifiedMenu::button(renderer,SDL_FRect{8,8,48,48});
    SDL_RenderPresent(renderer);
    auto top=readPixel(surface,32,18), bottom=readPixel(surface,32,46);
    for(int channel=0;channel<4;++channel)
        check(std::abs(int(top[channel])-int(bottom[channel]))<=1,"button tint is not flat");
    check(top!=background,"button tint was not drawn");
    check(readPixel(surface,8,8)==background,"rounded corner painted outside mask");
    check(readPixel(surface,2,2)==background,"button altered the surrounding scene");
    SDL_SetRenderDrawColor(renderer,background[0],background[1],background[2],background[3]);
    SDL_RenderClear(renderer);
    UnifiedMenu::sliderTrack(renderer,{8,16,48,20},0);
    SDL_RenderPresent(renderer);
    check(readPixel(surface,32,26)==background,"empty slider track has a background");

    {
        SDL_Texture* scene=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,64,64);
        check(scene!=nullptr,"create scene texture");
        check(SDL_SetRenderTarget(renderer,scene),"set scene target");
        SDL_SetRenderDrawColor(renderer,220,10,20,255); SDL_RenderClear(renderer);
        SDL_SetRenderDrawColor(renderer,20,230,30,255);
        const SDL_FRect half{32,0,32,64};
        SDL_RenderFillRect(renderer,&half);
        ModalBackdrop backdrop;
        check(backdrop.capture(renderer,scene,ModalBackdrop::Profile::GlassButtons,true),"capture scene");
        check(SDL_SetRenderTarget(renderer,nullptr),"restore output");
        SDL_SetRenderDrawColor(renderer,0,0,0,255); SDL_RenderClear(renderer);
        check(backdrop.drawOriginal(renderer),"draw sharp scene");
        SDL_RenderPresent(renderer);
        const Pixel red{220,10,20,255},green{20,230,30,255};
        check(readPixel(surface,31,32)==red && readPixel(surface,32,32)==green,
              "restored backdrop is blurred or tinted");
        {
            UnifiedMenu::ScopedSkin skin(renderer,&backdrop);
            UnifiedMenu::button(renderer,SDL_FRect{16,8,32,48});
        }
        SDL_RenderPresent(renderer);
        check(readPixel(surface,4,32)==red && readPixel(surface,60,32)==green,
              "backdrop blur escaped the button");
        SDL_DestroyTexture(scene);
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
}
