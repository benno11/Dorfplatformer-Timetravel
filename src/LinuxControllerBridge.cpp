#include "LinuxControllerBridge.h"
#if defined(__linux__) && !defined(__ANDROID__)
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <map>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

namespace LinuxControllerBridge {
namespace {
constexpr int maxDevices=16, maxAxes=16, maxButtons=64, maxHats=8;
static_assert(SDL_GAMEPAD_AXIS_COUNT<=maxAxes && SDL_GAMEPAD_BUTTON_COUNT<=32);
struct DeviceState {
    SDL_JoystickID id;
    Uint16 vendor,product,type,axes,buttons,hats;
    Uint8 mapped;
    char name[96];
    Sint16 axis[maxAxes];
    Uint8 button[maxButtons],hat[maxHats];
};
struct Snapshot {
    Uint32 count;
    DeviceState devices[maxDevices];
};
struct VirtualDevice {
    SDL_JoystickID id;
    SDL_Joystick* joystick;
};
int childSocket=-1;
Uint64 lastSnapshot=0;
std::map<SDL_JoystickID,VirtualDevice> virtualDevices;

void detach(VirtualDevice device) {
    SDL_CloseJoystick(device.joystick);
    SDL_DetachVirtualJoystick(device.id);
}
bool apply(const Snapshot& snapshot) {
    if(snapshot.count>maxDevices)return false;
    bool changed=false;
    for(auto it=virtualDevices.begin();it!=virtualDevices.end();) {
        const auto id=it->first;
        const bool present=std::any_of(snapshot.devices,snapshot.devices+snapshot.count,[&](const DeviceState& d){return d.id==id;});
        if(!present){detach(it->second);it=virtualDevices.erase(it);changed=true;}
        else ++it;
    }
    for(Uint32 i=0;i<snapshot.count;++i) {
        const auto& d=snapshot.devices[i];
        if(!d.id||d.axes>maxAxes||d.buttons>maxButtons||d.hats>maxHats||d.name[sizeof(d.name)-1])continue;
        auto it=virtualDevices.find(d.id);
        if(it==virtualDevices.end()) {
            SDL_VirtualJoystickDesc desc;
            SDL_INIT_INTERFACE(&desc);
            desc.type=d.mapped?static_cast<Uint16>(SDL_JOYSTICK_TYPE_GAMEPAD):d.type;
            desc.vendor_id=d.vendor;desc.product_id=d.product;
            desc.name=d.name;desc.naxes=d.axes;desc.nbuttons=d.buttons;desc.nhats=d.hats;
            if(d.mapped) {
                desc.axis_mask=(1u<<SDL_GAMEPAD_AXIS_COUNT)-1;
                desc.button_mask=~0u>>(32-SDL_GAMEPAD_BUTTON_COUNT);
            }
            const auto id=SDL_AttachVirtualJoystick(&desc);
            if(!id)continue;
            SDL_Joystick* joystick=SDL_OpenJoystick(id);
            if(!joystick){SDL_DetachVirtualJoystick(id);continue;}
            it=virtualDevices.emplace(d.id,VirtualDevice{id,joystick}).first;
            changed=true;
        }
        auto* joystick=it->second.joystick;
        for(int a=0;a<d.axes;++a)SDL_SetJoystickVirtualAxis(joystick,a,d.axis[a]);
        for(int b=0;b<d.buttons;++b)SDL_SetJoystickVirtualButton(joystick,b,d.button[b]!=0);
        for(int h=0;h<d.hats;++h)SDL_SetJoystickVirtualHat(joystick,h,d.hat[h]);
    }
    // Apply each snapshot before receiving the next one so short presses
    // followed by releases still generate both SDL events.
    SDL_UpdateJoysticks();
    return changed;
}

struct Physical {
    SDL_Gamepad* pad=nullptr;
    SDL_Joystick* joystick=nullptr;
    void close() {
        if(pad)SDL_CloseGamepad(pad);
        else if(joystick)SDL_CloseJoystick(joystick);
    }
};
class Publisher {
    std::map<SDL_JoystickID,Physical> devices;
    Uint64 nextScan=0,lastSent=0;
    Snapshot previous{};
    bool initialized=false;
public:
    unsigned interval() const {return devices.empty()?50:8;}
    ~Publisher() {
        for(auto& d:devices)d.second.close();
        if(initialized)SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    }
    bool service(int socket) {
        const auto now=SDL_GetTicks();
        if(!initialized && now>=nextScan) {
            SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1",SDL_HINT_OVERRIDE);
            initialized=SDL_InitSubSystem(SDL_INIT_GAMEPAD);
            if(!initialized)nextScan=now+1000;
        }
        if(!initialized)return true;
        SDL_UpdateGamepads();
        if(now>=nextScan) {
            nextScan=now+200;
            int count=0;
            SDL_JoystickID* ids=SDL_GetJoysticks(&count);
            if(ids) {
                for(auto it=devices.begin();it!=devices.end();) {
                    if(std::find(ids,ids+count,it->first)==ids+count||
                       !SDL_JoystickConnected(it->second.joystick)) {
                        it->second.close();it=devices.erase(it);
                    } else ++it;
                }
                for(int i=0;i<count && devices.size()<maxDevices;++i) {
                    const auto id=ids[i];
                    if(devices.count(id)||SDL_IsJoystickVirtual(id))continue;
                    Physical device;
                    if(SDL_IsGamepad(id))device.pad=SDL_OpenGamepad(id);
                    device.joystick=device.pad?SDL_GetGamepadJoystick(device.pad):SDL_OpenJoystick(id);
                    if(device.joystick)devices.emplace(id,device);
                    else device.close();
                }
                SDL_free(ids);
            }
        }
        Snapshot frame;
        std::memset(&frame,0,sizeof(frame));
        for(auto& item:devices) {
            auto& p=item.second;
            if(!SDL_JoystickConnected(p.joystick))continue;
            auto& d=frame.devices[frame.count++];
            d.id=item.first;d.mapped=p.pad!=nullptr;
            const char* name=p.pad?SDL_GetGamepadName(p.pad):SDL_GetJoystickName(p.joystick);
            SDL_strlcpy(d.name,name?name:"Controller",sizeof(d.name));
            d.vendor=SDL_GetJoystickVendor(p.joystick);d.product=SDL_GetJoystickProduct(p.joystick);
            d.type=SDL_GetJoystickType(p.joystick);
            if(p.pad) {
                d.axes=SDL_GAMEPAD_AXIS_COUNT;d.buttons=SDL_GAMEPAD_BUTTON_COUNT;
                for(int a=0;a<d.axes;++a) {
                    const auto axis=static_cast<SDL_GamepadAxis>(a);
                    const Sint16 v=SDL_GetGamepadAxis(p.pad,axis);
                    d.axis[a]=axis==SDL_GAMEPAD_AXIS_LEFT_TRIGGER||axis==SDL_GAMEPAD_AXIS_RIGHT_TRIGGER?
                        static_cast<Sint16>(std::clamp(int(v),0,32767)*2-32768):v;
                }
                for(int b=0;b<d.buttons;++b)d.button[b]=SDL_GetGamepadButton(p.pad,static_cast<SDL_GamepadButton>(b));
            } else {
                d.axes=std::clamp(SDL_GetNumJoystickAxes(p.joystick),0,maxAxes);
                d.buttons=std::clamp(SDL_GetNumJoystickButtons(p.joystick),0,maxButtons);
                d.hats=std::clamp(SDL_GetNumJoystickHats(p.joystick),0,maxHats);
                for(int a=0;a<d.axes;++a)d.axis[a]=SDL_GetJoystickAxis(p.joystick,a);
                for(int b=0;b<d.buttons;++b)d.button[b]=SDL_GetJoystickButton(p.joystick,b);
                for(int h=0;h<d.hats;++h)d.hat[h]=SDL_GetJoystickHat(p.joystick,h);
            }
        }
        SDL_FlushEvents(SDL_EVENT_FIRST,SDL_EVENT_LAST);
        if(lastSent && now-lastSent<200 && std::memcmp(&previous,&frame,sizeof(frame))==0)return true;
        const ssize_t sent=send(socket,&frame,sizeof(frame),MSG_NOSIGNAL|MSG_DONTWAIT);
        if(sent==sizeof(frame)){std::memcpy(&previous,&frame,sizeof(frame));lastSent=now;return true;}
        return sent<0&&(errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR);
    }
};
}

bool createChannel(int (&sockets)[2]) {
    sockets[0]=sockets[1]=-1;
    if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK|SOCK_CLOEXEC,0,sockets)!=0)return false;
    // The game can only receive; no requests or device paths reach the broker.
    if(::shutdown(sockets[0],SHUT_RD)==0&&::shutdown(sockets[1],SHUT_WR)==0)return true;
    close(sockets[0]);close(sockets[1]);sockets[0]=sockets[1]=-1;return false;
}
void beginChild(int socket){childSocket=socket;lastSnapshot=0;}
bool active(){return childSocket>=0;}
bool ready(){return active()&&lastSnapshot&&SDL_GetTicks()-lastSnapshot<=1500;}
bool poll() {
    if(!active()||!(SDL_WasInit(SDL_INIT_GAMEPAD)&SDL_INIT_GAMEPAD))return false;
    bool changed=false;
    // Bound the work on a frame following a stalled game thread.
    for(int i=0;i<64;++i) {
        Snapshot snapshot;
        const ssize_t received=recv(childSocket,&snapshot,sizeof(snapshot),MSG_DONTWAIT|MSG_TRUNC);
        if(received==sizeof(snapshot)){lastSnapshot=SDL_GetTicks();changed=apply(snapshot)||changed;}
        else if(received<0&&(errno==EAGAIN||errno==EWOULDBLOCK))break;
        else if(received<0&&errno==EINTR)continue;
        else if(received<=0){changed=changed||!virtualDevices.empty();shutdown();break;}
    }
    if(lastSnapshot && SDL_GetTicks()-lastSnapshot>1500 && !virtualDevices.empty()) {
        for(auto& device:virtualDevices)detach(device.second);
        virtualDevices.clear();
        changed=true;
    }
    return changed;
}
void shutdown() {
    if(SDL_WasInit(SDL_INIT_JOYSTICK)&SDL_INIT_JOYSTICK)
        for(auto& device:virtualDevices)detach(device.second);
    virtualDevices.clear();
    if(active())close(childSocket);
    childSocket=-1;
}
pid_t waitForChild(pid_t child,int& status,int socket) {
    if(socket>=0) {
        Publisher publisher;
        for(;;) {
            const pid_t result=waitpid(child,&status,WNOHANG);
            if(result==child||(result<0&&errno!=EINTR)){close(socket);return result;}
            if(!publisher.service(socket))break;
            SDL_Delay(publisher.interval());
        }
        close(socket);
    }
    pid_t result;
    do {result=waitpid(child,&status,0);}while(result<0&&errno==EINTR);
    return result;
}
}
#endif
