#include "InputSystem.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

// Deterministic SDL boundary: exercise the actual InputSystem without a USB,
// Bluetooth or window server dependency during release preparation.
struct SDL_Gamepad {
    bool attached=true, mapped=true, openable=true;
    SDL_JoystickType type=SDL_JOYSTICK_TYPE_GAMEPAD;
    Sint16 x=0;
    bool jump=false, start=false;
};
static std::map<SDL_JoystickID, SDL_Gamepad> devices;
static bool initialized=true, initAllowed=true, enumerationFails=false;
static Uint64 now=0;
static int opens=0, closes=0, mappings=0;
#if defined(__linux__) && !defined(__ANDROID__)
static std::map<std::string,std::string> hints;
namespace LinuxControllerBridge {
static bool connected=false, changed=false;
bool active(){return connected;}
bool ready(){return connected;}
bool poll(){const bool result=changed;changed=false;return result;}
void shutdown(){connected=false;}
}
#endif
struct SDL_Joystick { SDL_JoystickID id; };
static SDL_JoystickID* enumerate(int* count,bool mappedOnly) {
    if(enumerationFails){*count=0;return nullptr;}
    std::vector<SDL_JoystickID> ids;
    for(const auto& [id,p]:devices)
        if(p.attached&&(!mappedOnly||p.mapped))ids.push_back(id);
    *count=int(ids.size());ids.push_back(0);
    auto* out=static_cast<SDL_JoystickID*>(std::malloc(ids.size()*sizeof(SDL_JoystickID)));
    std::memcpy(out,ids.data(),ids.size()*sizeof(SDL_JoystickID));return out;
}
extern "C" {
SDL_JoystickID* SDL_GetGamepads(int* count){return enumerate(count,true);}
SDL_JoystickID* SDL_GetJoysticks(int* count){return enumerate(count,false);}
bool SDL_IsGamepad(SDL_JoystickID id){return devices.at(id).mapped;}
SDL_Gamepad* SDL_OpenGamepad(SDL_JoystickID id){
    auto& p=devices.at(id);if(!p.attached||!p.mapped||!p.openable)return nullptr;++opens;return &p;
}
void SDL_CloseGamepad(SDL_Gamepad*){++closes;}
SDL_Joystick* SDL_GetGamepadJoystick(SDL_Gamepad* pad){
    static SDL_Joystick borrowed{};
    for(auto& entry:devices)if(&entry.second==pad){borrowed.id=entry.first;return &borrowed;}
    return nullptr;
}
bool SDL_GamepadConnected(SDL_Gamepad* p){return p->attached;}
const char* SDL_GetGamepadName(SDL_Gamepad*){return "Test controller";}
const char* SDL_GetJoystickNameForID(SDL_JoystickID){return "Test gamepad";}
SDL_JoystickType SDL_GetJoystickTypeForID(SDL_JoystickID id){return devices.at(id).type;}
SDL_Joystick* SDL_OpenJoystick(SDL_JoystickID id){return new SDL_Joystick{id};}
void SDL_CloseJoystick(SDL_Joystick* p){delete p;}
int SDL_GetNumJoystickAxes(SDL_Joystick*){return 2;}
int SDL_GetNumJoystickButtons(SDL_Joystick*){return 8;}
int SDL_GetNumJoystickHats(SDL_Joystick*){return 1;}
Sint16 SDL_GetJoystickAxis(SDL_Joystick* joy,int axis){return axis==0?devices.at(joy->id).x:0;}
bool SDL_GetJoystickButton(SDL_Joystick* joy,int button){return button==0&&devices.at(joy->id).jump;}
Uint8 SDL_GetJoystickHat(SDL_Joystick*,int){return SDL_HAT_CENTERED;}
bool SDL_SetGamepadMapping(SDL_JoystickID id,const char* mapping){
    assert(std::strstr(mapping,"a:b0")&&std::strstr(mapping,"dpup:h0.1"));
    ++mappings;devices.at(id).mapped=true;return true;
}
SDL_GUID SDL_GetJoystickGUIDForID(SDL_JoystickID){return {};}
void SDL_GUIDToString(SDL_GUID,char* s,int size){std::snprintf(s,size,"03000000123400005678000000000000");}
SDL_InitFlags SDL_WasInit(SDL_InitFlags flags){return initialized?flags:0;}
bool SDL_InitSubSystem(SDL_InitFlags){initialized=initAllowed;return initialized;}
#if defined(__linux__) && !defined(__ANDROID__)
bool SDL_SetHintWithPriority(const char* name,const char* value,SDL_HintPriority priority) {
    assert(priority==SDL_HINT_DEFAULT);hints[name]=value;return true;
}
#endif
void SDL_SetGamepadEventsEnabled(bool){}
void SDL_SetJoystickEventsEnabled(bool){}
void SDL_UpdateGamepads(){}
Uint64 SDL_GetTicks(){return now;}
const char* SDL_GetError(){return "simulated SDL error";}
void SDL_Log(const char*,...){}
void SDL_free(void* p){std::free(p);}
Sint16 SDL_GetGamepadAxis(SDL_Gamepad* pad,SDL_GamepadAxis axis){return axis==SDL_GAMEPAD_AXIS_LEFTX?pad->x:0;}
bool SDL_GetGamepadButton(SDL_Gamepad* pad,SDL_GamepadButton b){return (pad->jump&&b==SDL_GAMEPAD_BUTTON_SOUTH)||(pad->start&&b==SDL_GAMEPAD_BUTTON_START);}
}
static SDL_Event button(SDL_JoystickID id){
    SDL_Event e{};e.type=SDL_EVENT_GAMEPAD_BUTTON_DOWN;e.gbutton.which=id;e.gbutton.button=SDL_GAMEPAD_BUTTON_SOUTH;return e;
}
int main(){
    InputSystem input;
    devices[1]={};devices[2]={};
    input.scanConnected();
    assert(input.connectedCount()==2);
    // Controller 1 may be an Android remote or another idle device. A press
    // on controller 2 must select that device for gameplay as well as menus.
    devices[2].x=24000;devices[2].jump=true;
    auto e=button(2);InputSystem::dispatch(e);
    assert(input.gameplayJumpHeld()&&input.gameplayMoveX()>0.6f);
    // Drift from an inactive device must not steal active gameplay input.
    e={};e.type=SDL_EVENT_GAMEPAD_AXIS_MOTION;e.gaxis.which=1;
    e.gaxis.axis=SDL_GAMEPAD_AXIS_LEFTX;e.gaxis.value=3000;
    InputSystem::dispatch(e);assert(input.gameplayJumpHeld());

    // Delayed opens and missed hotplug events recover via the regular pump.
    devices[3]={};devices[3].openable=false;
    now+=1000;InputSystem::service();assert(input.connectedCount()==2);
    devices[3].openable=true;
    now+=1000;InputSystem::service();assert(input.connectedCount()==3);
    devices[2].attached=false;
    now+=1000;InputSystem::service();assert(input.connectedCount()==2);
    assert(!input.gameplayJumpHeld());

    // No disconnect is inferred from a failed enumeration.
    enumerationFails=true;now+=1000;InputSystem::service();
    assert(input.connectedCount()==2);enumerationFails=false;

    // Focus/foreground rescans immediately; SDL-mapped controllers remain
    // untouched and only a gamepad-shaped unknown device receives a fallback.
    devices[4]={};devices[4].mapped=false;
    devices[5]={};devices[5].mapped=false;devices[5].type=SDL_JOYSTICK_TYPE_WHEEL;
    e={};e.type=SDL_EVENT_DID_ENTER_FOREGROUND;InputSystem::dispatch(e);
    assert(input.connectedCount()==3&&mappings==1&&!devices[5].mapped);
    e=button(4);devices[4].jump=true;InputSystem::dispatch(e);
    assert(input.gameplayJumpHeld());
    e={};e.type=SDL_EVENT_JOYSTICK_REMOVED;e.jdevice.which=4;
    devices[4].attached=false;InputSystem::dispatch(e);
    assert(input.connectedCount()==2&&!input.gameplayJumpHeld());

    // The global switch filters both navigation and held gameplay input,
    // yet controller discovery and diagnostics remain available.
    devices[1].jump=true;
    e=button(1);assert(InputSystem::dispatch(e));assert(input.gameplayJumpHeld());
    InputSystem::setEnabled(false);
    assert(!InputSystem::enabled()&&!input.hasGamepad()&&!input.gameplayJumpHeld());
    e=button(1);assert(!InputSystem::dispatch(e));
    assert(InputSystem::diagnostics().detected==3);
    e={};e.type=SDL_EVENT_KEY_DOWN;assert(InputSystem::dispatch(e));
    InputSystem::setEnabled(true);
    assert(InputSystem::enabled()&&input.hasGamepad());
    // Selected device can be disabled without losing other connected pads.
    while(InputSystem::diagnostics().selection.rfind("1/",0)!=0)InputSystem::nextDevice();
    InputSystem::toggleSelectedDevice();
    e=button(1);assert(!InputSystem::dispatch(e));
    assert(input.hasGamepad()&&!input.gameplayJumpHeld());
    assert(!InputSystem::diagnostics().deviceEnabled);
    InputSystem::toggleSelectedDevice();
    e=button(1);assert(InputSystem::dispatch(e)&&input.gameplayJumpHeld());
    {
        InputSystem::TestScope test;
        InputSystem::setTesting(true);
        assert(!input.gameplayJumpHeld());
        e=button(1);assert(!InputSystem::dispatch(e));
        assert(InputSystem::diagnostics().face=="South");
        assert(InputSystem::diagnostics().rawButtons.find(" 0")!=std::string::npos);
        devices[1].start=true;
        assert(InputSystem::testExitHeld());
        devices[1].start=false;
        // An unmapped device remains selectable and raw axes are readable.
        InputSystem::nextDevice();InputSystem::nextDevice();
        assert(!InputSystem::diagnostics().gamepad);
        assert(InputSystem::diagnostics().rawAxes.rfind("2:",0)==0);
        devices[5].x=16384;devices[5].jump=true;now+=100;
        assert(InputSystem::diagnostics().rawAxes.find("50%")!=std::string::npos);
        assert(InputSystem::diagnostics().rawButtons.find(" 0")!=std::string::npos);
    }
    e=button(1);assert(InputSystem::dispatch(e)&&input.gameplayJumpHeld());
    input.shutdown();assert(opens==closes);
    // Initial gamepad subsystem failure is nonfatal and retried.
    initialized=false;initAllowed=false;
    input.scanConnected();assert(input.connectedCount()==0);
    initAllowed=true;now+=1000;InputSystem::service();
    assert(input.connectedCount()==2);input.shutdown();assert(opens==closes);
#if defined(__linux__) && !defined(__ANDROID__)
    devices.clear();
    LinuxControllerAccess::sandboxActive=true;
    input.scanConnected();
    assert(InputSystem::diagnostics().scan.find("Connect and restart")!=std::string::npos);
    LinuxControllerAccess::permittedPaths="/dev/input/event19";
    initialized=false;
    input.scanConnected();
    assert(hints[SDL_HINT_JOYSTICK_DEVICE]=="/dev/input/event19");
    assert(hints[SDL_HINT_JOYSTICK_HIDAPI]=="0");
    assert(InputSystem::diagnostics().scan.find("SDL sees no controller")!=std::string::npos);
    devices[19]={};input.scanConnected();
    assert(InputSystem::diagnostics().scan=="SDL ready");
    assert(InputSystem::diagnostics().detected==1);
    input.shutdown();assert(opens==closes);
    devices.clear();
    LinuxControllerBridge::connected=true;
    input.scanConnected();
    assert(InputSystem::diagnostics().scan=="Linux hot-plug ready");
    devices[20]={};
    LinuxControllerBridge::changed=true;
    InputSystem::service();
    assert(input.connectedCount()==1);
    devices[20].attached=false;
    LinuxControllerBridge::changed=true;
    InputSystem::service();
    assert(input.connectedCount()==0);
    devices[21]={};
    LinuxControllerBridge::changed=true;
    InputSystem::service();
    assert(input.connectedCount()==1);
    input.shutdown();assert(opens==closes);
#endif
    std::puts("Controller detection, enablement, input capture, mapping and diagnostics tests passed");
}

