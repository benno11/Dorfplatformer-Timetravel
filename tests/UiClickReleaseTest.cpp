#include "UiClickRelease.h"
#include <stdexcept>
#include <iostream>
static void require(bool v,const char* why){if(!v)throw std::runtime_error(why);}
int main(){
    using namespace SoundEvents;
    UiClickRelease::Tracker t;
    const unsigned click=1u<<static_cast<unsigned>(Event::Click);
    take();
    SDL_Event e{};
    e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;e.button.which=1;e.button.button=SDL_BUTTON_LEFT;
    t.observe(e);t.request();t.request();
    require(take()==0,"Press played click");
    e.type=SDL_EVENT_MOUSE_BUTTON_UP;e.button.which=2;t.observe(e);
    require(take()==0,"Unrelated release played click");
    e.button.which=1;t.observe(e);t.request();
    require(take()==click && take()==0,"Matching mouse release must play once");
    e={};e.type=SDL_EVENT_FINGER_DOWN;e.tfinger.touchID=1;e.tfinger.fingerID=3;
    t.observe(e);t.request();
    require(take()==0,"Touch press played click");
    e.type=SDL_EVENT_FINGER_CANCELED;t.observe(e);
    e.type=SDL_EVENT_FINGER_UP;t.observe(e);
    require(take()==0,"Canceled touch played click");
    t.request();require(take()==click,"Release-driven action failed");
    t.request();require(take()==0,"Release action duplicated click");
    e={};e.type=SDL_EVENT_KEY_DOWN;e.key.scancode=SDL_SCANCODE_RETURN;
    t.observe(e);t.request();require(take()==0,"Key press played click");
    e.type=SDL_EVENT_KEY_UP;t.observe(e);require(take()==click,"Key release failed");
    e={};e.type=SDL_EVENT_GAMEPAD_BUTTON_DOWN;e.gbutton.which=1;e.gbutton.button=SDL_GAMEPAD_BUTTON_SOUTH;
    t.observe(e);t.request();require(take()==0,"Controller press played click");
    e.type=SDL_EVENT_GAMEPAD_BUTTON_UP;t.observe(e);require(take()==click,"Controller release failed");
    e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;e.button.which=SDL_TOUCH_MOUSEID;e.button.button=SDL_BUTTON_LEFT;
    t.observe(e);t.request();require(take()==0,"Synthesized mouse press armed a click");
    e.type=SDL_EVENT_MOUSE_BUTTON_UP;t.observe(e);t.request();require(take()==0,"Synthesized mouse duplicated touch");
    std::cout<<"UI release sound regression passed\n";
}
