// Exercise the actual one-way IPC and virtual device reconciliation without
// depending on physical USB hardware or the runner's SDL shared library.
#include "../src/LinuxControllerBridge.cpp"
#include <cassert>
#include <cstdio>

struct SDL_Joystick {
    SDL_JoystickID id;
    std::array<Sint16,16> axes{};
    std::array<bool,64> buttons{};
    std::array<Uint8,8> hats{};
};
static std::map<SDL_JoystickID,SDL_Joystick> pads;
static SDL_JoystickID nextId=100;
static int updates=0,attached=0,detached=0;
static Uint64 ticks=1;
static bool physicalConnected=false;
static SDL_Joystick physical{19};
struct SDL_Gamepad {};
static SDL_Gamepad gamepad;
extern "C" {
SDL_InitFlags SDL_WasInit(SDL_InitFlags flags){return flags;}
SDL_JoystickID SDL_AttachVirtualJoystick(const SDL_VirtualJoystickDesc* d) {
    assert(d->type==SDL_JOYSTICK_TYPE_GAMEPAD && d->naxes==SDL_GAMEPAD_AXIS_COUNT);
    ++attached;const auto id=++nextId;pads[id].id=id;return id;
}
SDL_Joystick* SDL_OpenJoystick(SDL_JoystickID id){return id==19?&physical:&pads.at(id);}
void SDL_CloseJoystick(SDL_Joystick*){}
bool SDL_DetachVirtualJoystick(SDL_JoystickID id){++detached;return pads.erase(id)==1;}
bool SDL_SetJoystickVirtualAxis(SDL_Joystick* p,int a,Sint16 value){p->axes.at(a)=value;return true;}
bool SDL_SetJoystickVirtualButton(SDL_Joystick* p,int b,bool down){p->buttons.at(b)=down;return true;}
bool SDL_SetJoystickVirtualHat(SDL_Joystick* p,int h,Uint8 value){p->hats.at(h)=value;return true;}
void SDL_UpdateJoysticks(){++updates;}
Uint64 SDL_GetTicks(){return ticks;}
bool SDL_InitSubSystem(SDL_InitFlags){return true;}
void SDL_QuitSubSystem(SDL_InitFlags){}
bool SDL_SetHintWithPriority(const char*,const char*,SDL_HintPriority){return true;}
void SDL_UpdateGamepads(){}
void SDL_FlushEvents(Uint32,Uint32){}
SDL_JoystickID* SDL_GetJoysticks(int* count) {
    *count=physicalConnected?1:0;
    auto* ids=static_cast<SDL_JoystickID*>(std::malloc(2*sizeof(SDL_JoystickID)));
    ids[0]=physicalConnected?19:0;ids[1]=0;return ids;
}
void SDL_free(void* p){std::free(p);}
bool SDL_IsJoystickVirtual(SDL_JoystickID id){return id>=100;}
bool SDL_JoystickConnected(SDL_Joystick* p){return p==&physical?physicalConnected:true;}
bool SDL_IsGamepad(SDL_JoystickID){return true;}
SDL_Gamepad* SDL_OpenGamepad(SDL_JoystickID){return &gamepad;}
void SDL_CloseGamepad(SDL_Gamepad*){}
SDL_Joystick* SDL_GetGamepadJoystick(SDL_Gamepad*){return &physical;}
const char* SDL_GetGamepadName(SDL_Gamepad*){return "Xbox Series X Controller";}
const char* SDL_GetJoystickName(SDL_Joystick*){return "Raw joystick";}
size_t SDL_strlcpy(char* dst,const char* src,size_t size){std::snprintf(dst,size,"%s",src);return std::strlen(src);}
Uint16 SDL_GetJoystickVendor(SDL_Joystick*){return 0x045e;}
Uint16 SDL_GetJoystickProduct(SDL_Joystick*){return 0x0b13;}
SDL_JoystickType SDL_GetJoystickType(SDL_Joystick*){return SDL_JOYSTICK_TYPE_GAMEPAD;}
Sint16 SDL_GetGamepadAxis(SDL_Gamepad*,SDL_GamepadAxis a){return physical.axes[a];}
bool SDL_GetGamepadButton(SDL_Gamepad*,SDL_GamepadButton b){return physical.buttons[b];}
int SDL_GetNumJoystickAxes(SDL_Joystick*){return 6;}
int SDL_GetNumJoystickButtons(SDL_Joystick*){return 15;}
int SDL_GetNumJoystickHats(SDL_Joystick*){return 1;}
Sint16 SDL_GetJoystickAxis(SDL_Joystick* p,int a){return p->axes[a];}
bool SDL_GetJoystickButton(SDL_Joystick* p,int b){return p->buttons[b];}
Uint8 SDL_GetJoystickHat(SDL_Joystick* p,int h){return p->hats[h];}
}
int main() {
    using namespace LinuxControllerBridge;
    int sockets[2];
    assert(createChannel(sockets));
    beginChild(sockets[1]);
    // The game must never be able to issue requests to the supervisor.
    assert(send(sockets[1],"bad",3,MSG_NOSIGNAL)==-1 && errno==EPIPE);
    Snapshot frame{};
    auto sendFrame=[&](){assert(send(sockets[0],&frame,sizeof(frame),MSG_NOSIGNAL)==sizeof(frame));};
    sendFrame();assert(!poll()&&pads.empty());
    frame.count=1;
    auto& d=frame.devices[0];
    d.id=19;d.mapped=1;d.axes=SDL_GAMEPAD_AXIS_COUNT;d.buttons=SDL_GAMEPAD_BUTTON_COUNT;
    std::strcpy(d.name,"Xbox Series X Controller");
    d.button[SDL_GAMEPAD_BUTTON_DPAD_RIGHT]=1;d.axis[SDL_GAMEPAD_AXIS_LEFTX]=20000;
    sendFrame();assert(poll()&&attached==1&&pads.size()==1);
    assert(pads.begin()->second.buttons[SDL_GAMEPAD_BUTTON_DPAD_RIGHT]);
    assert(pads.begin()->second.axes[SDL_GAMEPAD_AXIS_LEFTX]==20000);
    d.button[SDL_GAMEPAD_BUTTON_DPAD_RIGHT]=0;
    sendFrame();assert(!poll()&&!pads.begin()->second.buttons[SDL_GAMEPAD_BUTTON_DPAD_RIGHT]);
    frame.count=0;sendFrame();assert(poll()&&pads.empty()&&detached==1);
    frame.count=1;d.id=20;sendFrame();assert(poll()&&attached==2);
    close(sockets[0]);assert(poll()&&pads.empty()&&!active());
    assert(updates>=5 && detached==2);
    // Exercise the real publisher and receiver together: enumeration,
    // movement, release, disconnect, reconnect, and analog trigger scaling.
    assert(createChannel(sockets));beginChild(sockets[1]);
    {
        Publisher publisher;
        assert(publisher.service(sockets[0]));assert(!poll());
        physicalConnected=true;ticks+=201;
        physical.buttons[SDL_GAMEPAD_BUTTON_DPAD_UP]=true;
        physical.axes[SDL_GAMEPAD_AXIS_LEFT_TRIGGER]=32767;
        assert(publisher.service(sockets[0])&&poll());
        assert(pads.size()==1&&pads.begin()->second.buttons[SDL_GAMEPAD_BUTTON_DPAD_UP]);
        assert(pads.begin()->second.axes[SDL_GAMEPAD_AXIS_LEFT_TRIGGER]==32766);
        physical.buttons[SDL_GAMEPAD_BUTTON_DPAD_UP]=false;
        physical.axes[SDL_GAMEPAD_AXIS_LEFT_TRIGGER]=0;ticks+=8;
        assert(publisher.service(sockets[0])&&!poll());
        assert(!pads.begin()->second.buttons[SDL_GAMEPAD_BUTTON_DPAD_UP]);
        assert(pads.begin()->second.axes[SDL_GAMEPAD_AXIS_LEFT_TRIGGER]==-32768);
        physicalConnected=false;ticks+=8;
        assert(publisher.service(sockets[0])&&poll()&&pads.empty());
        physicalConnected=true;ticks+=201;
        assert(publisher.service(sockets[0])&&poll()&&pads.size()==1);
    }
    // If the supervisor stops publishing, release all held state.
    ticks+=1501;assert(poll()&&pads.empty()&&active()&&!ready());
    close(sockets[0]);assert(!poll()&&!active()&&pads.empty());
    std::puts("Linux controller bridge: publisher, one-way IPC, hot-plug, input, unplug and EOF passed");
}
