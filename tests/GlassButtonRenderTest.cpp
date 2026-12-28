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
    check(SDL_Init(0),"SDL initialization");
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

    // A real window was previously skipped entirely in unified mode.
    // Test the fallback path first: it requires neither textures nor blur.
    SDL_SetRenderDrawColor(renderer,background[0],background[1],background[2],background[3]);
    SDL_RenderClear(renderer);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer,17,29,53,71);
    UnifiedMenu::setEnabled(true);
    UnifiedMenu::window(renderer,SDL_Rect{8,8,48,48});
    Uint8 r=0,g=0,b=0,a=0;
    SDL_BlendMode blend{};
    SDL_GetRenderDrawColor(renderer,&r,&g,&b,&a);
    SDL_GetRenderDrawBlendMode(renderer,&blend);
    check(r==17&&g==29&&b==53&&a==71&&blend==SDL_BLENDMODE_NONE,
          "window leaked renderer state");
    SDL_RenderPresent(renderer);
    const auto interior=readPixel(surface,32,32);
    check(interior!=background && interior[2]>45 && interior[2]<background[2],
          "window is invisible or its surface is opaque");
    bool edgeVisible=false;
    for(int y=8;y<=12;++y) if(readPixel(surface,32,y)[0]>140) edgeVisible=true;
    check(edgeVisible,"window frame is missing");
    check(readPixel(surface,2,2)==background&&readPixel(surface,8,8)==background,
          "window affects pixels outside rounded bounds");
    SDL_SetRenderDrawColor(renderer,background[0],background[1],background[2],background[3]);
    SDL_RenderClear(renderer);
    UnifiedMenu::window(renderer,SDL_Rect{8,8,48,48},0);
    SDL_RenderPresent(renderer);
    check(readPixel(surface,32,32)==background,"hidden animation state rendered a window");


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
        // Restoring a window must not reintroduce a full-screen dim/blur.
        check(backdrop.drawOriginal(renderer),"restore sharp scene before window");
        {
            UnifiedMenu::ScopedSkin skin(renderer,&backdrop);
            UnifiedMenu::window(renderer,SDL_Rect{12,6,40,52});
        }
        SDL_RenderPresent(renderer);
        const auto center=readPixel(surface,32,32);
        check(center[0]>35 && center[1]>45 && center!=red && center!=green,
              "window did not sample and blend its cached background");
        check(readPixel(surface,4,32)==red&&readPixel(surface,60,32)==green,
              "window blurred pixels outside its bounds");

        // Simplified graphics disables all blur but not the window itself.
        GraphicsEffects::simplified=true;
        check(backdrop.drawOriginal(renderer),"restore scene for simplified graphics");
        {
            UnifiedMenu::ScopedSkin skin(renderer,&backdrop);
            UnifiedMenu::window(renderer,SDL_Rect{12,6,40,52});
        }
        SDL_RenderPresent(renderer);
        const auto simplified=readPixel(surface,20,32);
        check(simplified!=red&&simplified[0]>60&&simplified[0]<red[0],
              "simplified graphics removed or made the window opaque");
        check(readPixel(surface,4,32)==red&&readPixel(surface,60,32)==green,
              "simplified window fill escaped its bounds");
        GraphicsEffects::simplified=false;

        SDL_DestroyTexture(scene);
    }
    UnifiedMenu::setEnabled(false);
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    SDL_Quit();
}
