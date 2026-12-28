// Run against the exact SDL3 library shipped in the Linux package.
#include "../src/LinuxControllerBridge.cpp"
#include <cassert>
#include <cstdio>

int main() {
    using namespace LinuxControllerBridge;
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
    assert(SDL_Init(SDL_INIT_GAMEPAD));
    int sockets[2];
    assert(createChannel(sockets));beginChild(sockets[1]);
    Snapshot snapshot{};
    auto transmit=[&](){assert(send(sockets[0],&snapshot,sizeof(snapshot),MSG_NOSIGNAL)==sizeof(snapshot));};
    transmit();assert(!poll());
    snapshot.count=1;
    auto& d=snapshot.devices[0];
    d.id=19;d.mapped=1;d.vendor=0x045e;d.product=0x0b13;
    d.axes=SDL_GAMEPAD_AXIS_COUNT;d.buttons=SDL_GAMEPAD_BUTTON_COUNT;
    std::strcpy(d.name,"Xbox Series X Controller regression fixture");
    d.axis[SDL_GAMEPAD_AXIS_LEFT_TRIGGER]=d.axis[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER]=-32768;
    transmit();assert(poll());
    const auto id=virtualDevices.at(d.id).id;
    assert(SDL_IsGamepad(id));
    auto* pad=SDL_OpenGamepad(id);assert(pad);
    SDL_FlushEvents(SDL_EVENT_FIRST,SDL_EVENT_LAST);
    d.button[SDL_GAMEPAD_BUTTON_DPAD_RIGHT]=1;
    d.axis[SDL_GAMEPAD_AXIS_LEFT_TRIGGER]=32766;
    transmit();poll();
    assert(SDL_GetGamepadButton(pad,SDL_GAMEPAD_BUTTON_DPAD_RIGHT));
    assert(SDL_GetGamepadAxis(pad,SDL_GAMEPAD_AXIS_LEFT_TRIGGER)>32000);
    bool pressed=false;
    SDL_Event e{};
    while(SDL_PollEvent(&e))if(e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN&&e.gbutton.which==id&&
        e.gbutton.button==SDL_GAMEPAD_BUTTON_DPAD_RIGHT)pressed=true;
    assert(pressed);
    d.button[SDL_GAMEPAD_BUTTON_DPAD_RIGHT]=0;
    d.axis[SDL_GAMEPAD_AXIS_LEFT_TRIGGER]=-32768;
    transmit();poll();
    assert(!SDL_GetGamepadButton(pad,SDL_GAMEPAD_BUTTON_DPAD_RIGHT));
    assert(SDL_GetGamepadAxis(pad,SDL_GAMEPAD_AXIS_LEFT_TRIGGER)<=1);
    snapshot.count=0;transmit();assert(poll());assert(!SDL_GamepadConnected(pad));
    SDL_CloseGamepad(pad);
    snapshot.count=1;d.id=20;transmit();assert(poll());
    assert(SDL_IsGamepad(virtualDevices.at(d.id).id));
    close(sockets[0]);poll();assert(!active()&&virtualDevices.empty());
    SDL_Quit();
    std::puts("Native SDL3 virtual gamepad hot-plug, D-pad events, triggers and disconnect passed");
}
