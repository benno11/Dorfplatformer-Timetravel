#pragma once
#if defined(__linux__) && !defined(__ANDROID__)
#include <algorithm>
#include <array>
#include <climits>
#include <filesystem>
#include <string>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace LinuxControllerAccess {
// Grant individual gamepad inodes, never the entire raw input directory.
inline bool sandboxActive = false;
inline std::string permittedPaths;

constexpr unsigned wordBits=sizeof(unsigned long)*CHAR_BIT;
using KeyBits=std::array<unsigned long,(KEY_CNT+wordBits-1)/wordBits>;
using RelBits=std::array<unsigned long,(REL_CNT+wordBits-1)/wordBits>;
template<class Bits> inline bool bit(const Bits& bits,unsigned code) {
    return (bits[code/wordBits]>>(code%wordBits))&1UL;
}
template<class Bits> inline bool any(const Bits& bits,unsigned first,unsigned last) {
    for(unsigned code=first;code<=last;++code)if(bit(bits,code))return true;
    return false;
}
inline bool isController(const KeyBits& keys,const RelBits& relative) {
    // Reject keyboards and pointer devices, including combined interfaces.
    // Media/share keys are legitimate on modern Xbox controllers.
    if(any(keys,KEY_1,KEY_0)||any(keys,KEY_Q,KEY_P)||any(keys,KEY_A,KEY_L)||
       any(keys,KEY_Z,KEY_M)||bit(keys,KEY_ENTER)||bit(keys,KEY_SPACE)||
       bit(keys,KEY_LEFTCTRL)||bit(keys,KEY_RIGHTCTRL)||bit(keys,KEY_LEFTSHIFT)||
       bit(keys,KEY_RIGHTSHIFT)||bit(keys,KEY_LEFTALT)||bit(keys,KEY_RIGHTALT)||
       any(keys,BTN_MOUSE,BTN_TASK)||bit(relative,REL_X)||bit(relative,REL_Y))return false;
    return any(keys,BTN_JOYSTICK,BTN_DEAD)||any(keys,BTN_GAMEPAD,BTN_THUMBR)||
           any(keys,BTN_DPAD_UP,BTN_DPAD_RIGHT);
}
inline bool isEvdevController(int fd) {
    struct stat st{};
    if(fstat(fd,&st)!=0||!S_ISCHR(st.st_mode))return false;
    KeyBits keys{};
    RelBits relative{};
    return ioctl(fd,EVIOCGBIT(EV_KEY,sizeof(keys)),keys.data())>=0 &&
           ioctl(fd,EVIOCGBIT(EV_REL,sizeof(relative)),relative.data())>=0 &&
           isController(keys,relative);
}

// Keep the verified descriptor open until the caller has installed its rule,
// so replacing a node between verification and grant cannot widen access.
template<class Grant,class Probe> std::string collect(const std::filesystem::path& directory,Grant grant,Probe probe) {
    std::string paths;
    std::error_code error;
    for(std::filesystem::directory_iterator it(directory,error),end;!error&&it!=end;it.increment(error)) {
        const auto name=it->path().filename().string();
        if(name.size()<=5||name.compare(0,5,"event")!=0||
           !std::all_of(name.begin()+5,name.end(),[](char c){return c>='0'&&c<='9';}))continue;
        const int fd=open(it->path().c_str(),O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);
        if(fd<0)continue;
        if(probe(fd)&&grant(fd,it->path())) {
            if(!paths.empty())paths+=',';
            paths+=it->path().string();
        }
        close(fd);
    }
    return paths;
}
}
#endif
