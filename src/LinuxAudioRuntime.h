#pragma once
#if defined(__linux__) && !defined(__ANDROID__)
#include <cstdlib>
#include <filesystem>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>

namespace LinuxAudioRuntime {
// Return an fd for just PulseAudio's private runtime directory. No access to
// sibling session services is implied; callers own and must close this fd.
inline int openPulseDirectory() {
    const char* xdg=std::getenv("XDG_RUNTIME_DIR");
    const auto path=xdg && *xdg ? std::filesystem::path(xdg) :
        std::filesystem::path("/run/user")/std::to_string(getuid());
    int runtime=open(path.c_str(),O_PATH|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(runtime<0)return -1;
    struct stat st{};
    const bool owned=fstat(runtime,&st)==0 && st.st_uid==geteuid() && !(st.st_mode&0077);
    int pulse=-1;
    if(owned && (mkdirat(runtime,"pulse",0700)==0 || errno==EEXIST)) {
        pulse=openat(runtime,"pulse",O_PATH|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        if(pulse>=0 && (fstat(pulse,&st)!=0 || st.st_uid!=geteuid() || (st.st_mode&0077))) {
            close(pulse);pulse=-1;
        }
    }
    close(runtime);return pulse;
}
}
#endif
