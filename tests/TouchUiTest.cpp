#include "UiHoverInput.h"
#include "TouchPausePolicy.h"
#include "TouchControlStyle.h"
#include <iostream>
#include <stdexcept>

static void require(bool condition,const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    UiHoverInput::Tracker mouse(true), touch(false);
    require(mouse.allowsHover() && !touch.allowsHover(), "Initial pointer source policy");
    SDL_Event event{};
    event.type=SDL_EVENT_FINGER_DOWN; event.tfinger.touchID=1;
    mouse.observe(event);
    require(!mouse.allowsHover(), "Touch press must suppress hover");
    event.type=SDL_EVENT_FINGER_UP;
    mouse.observe(event);
    require(!mouse.allowsHover(), "Touch release must not re-enable hover");
    event.type=SDL_EVENT_MOUSE_MOTION; event.motion.which=SDL_TOUCH_MOUSEID;
    mouse.observe(event);
    require(!mouse.allowsHover(), "Synthetic mouse motion must not play hover");
    event.motion.which=1;
    mouse.observe(event);
    require(mouse.allowsHover(), "Physical mouse should restore hover");
    event.type=SDL_EVENT_FINGER_DOWN; event.tfinger.touchID=SDL_MOUSE_TOUCHID;
    mouse.observe(event);
    require(mouse.allowsHover(), "Synthetic finger from mouse should not suppress mouse hover");
    static_assert(TouchPauseButton::defaultAndroidEnabled);
    static_assert(TouchPauseButton::shouldShow(false,true,true));
    static_assert(!TouchPauseButton::shouldShow(false,true,false));
    static_assert(TouchPauseButton::shouldShow(true,false,false));
    static_assert(!TouchPauseButton::shouldShow(false,false,true));

    require(SDL_Init(0), "SDL initialization failed");
    auto* surface=SDL_CreateSurface(128,96,SDL_PIXELFORMAT_RGBA32);
    require(surface!=nullptr,"Surface allocation");
    auto* renderer=SDL_CreateSoftwareRenderer(surface);
    require(renderer!=nullptr,"Software renderer");
    auto* scene=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,128,96);
    require(scene!=nullptr,"Scene texture");
    {
        ModalBackdrop backdrop;
        require(SDL_SetRenderTarget(renderer,scene),"Scene target");
        SDL_SetRenderDrawColor(renderer,255,0,0,255);SDL_RenderClear(renderer);
        SDL_SetRenderDrawColor(renderer,0,0,255,255);
        const SDL_FRect right{64,0,64,96};
        require(SDL_RenderFillRect(renderer,&right),"Draw source colors");
        require(backdrop.capture(renderer,scene,ModalBackdrop::Profile::TouchControls),"Capture touch blur");
        require(SDL_GetRenderTarget(renderer)==scene,"Capture must restore original target");
        float w=0,h=0;
        require(SDL_GetTextureSize(backdrop.texture(),&w,&h) && w==16 && h==12,"Touch blur should use eighth-resolution targets");
        require(SDL_SetRenderTarget(renderer,nullptr),"Set output");
        SDL_SetRenderDrawColor(renderer,0,255,0,255);SDL_RenderClear(renderer);
        TouchControlStyle::draw(renderer,{32,16,64,64},&backdrop);
        require(SDL_RenderPresent(renderer),"Present rounded control");
        Uint8 r=0,g=0,b=0,a=0;
        require(SDL_ReadSurfacePixel(surface,33,17,&r,&g,&b,&a) && g>=250 && r<=5 && b<=5,
                "Rounded corner must leave the background outside the button intact");
        require(SDL_ReadSurfacePixel(surface,64,48,&r,&g,&b,&a) && r>15 && b>15 && g<180,
                "Button center must show the blurred scene's mixed colors");
        // Changing profile on the same canvas must not reuse incorrect-size targets.
        require(backdrop.capture(renderer,scene,ModalBackdrop::Profile::Modal),"Capture modal profile");
        require(SDL_GetTextureSize(backdrop.texture(),&w,&h) && w==32 && h==24,"Modal blur target size changed");
    }
    SDL_DestroyTexture(scene);
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    SDL_Quit();
    std::cout << "Touch UI policy and render tests passed\n";
}
