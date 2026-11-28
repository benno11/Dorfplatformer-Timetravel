#include "LinuxAudioRuntime.h"
#include <chrono>
#include <stdexcept>
#include <iostream>
#include <dlfcn.h>
static void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main(){
    namespace fs=std::filesystem;
    auto root=fs::temp_directory_path()/("df-pulse-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup{fs::path path;~Cleanup(){std::error_code ec;fs::remove_all(path,ec);}} cleanup{root};
    fs::create_directories(root/"runtime");fs::create_directory(root/"private");
    chmod((root/"runtime").c_str(),0700);chmod((root/"private").c_str(),0700);
    setenv("XDG_RUNTIME_DIR",(root/"runtime").c_str(),1);
    int fd=LinuxAudioRuntime::openPulseDirectory();require(fd>=0,"Prepare missing private PulseAudio directory");close(fd);
    struct stat st{};require(stat((root/"runtime/pulse").c_str(),&st)==0 && (st.st_mode&0777)==0700,"Pulse directory must be private");
    fd=LinuxAudioRuntime::openPulseDirectory();require(fd>=0,"Existing owned Pulse directory accepted");close(fd);
    void* library=dlopen("libpulse.so.0",RTLD_LAZY|RTLD_LOCAL);
    if(library){
        auto directory=reinterpret_cast<char*(*)()>(dlsym(library,"pa_get_runtime_dir"));
        auto release=reinterpret_cast<void(*)(void*)>(dlsym(library,"pa_xfree"));
        if(directory && release){char* result=directory();require(result,"PulseAudio accepts prepared runtime directory");
            require(fs::path(result)==root/"runtime/pulse","PulseAudio uses the intended directory");release(result);
            std::cout<<"Native PulseAudio runtime directory check passed\n";}
        dlclose(library);
    }
    chmod((root/"runtime/pulse").c_str(),0755);
    require(LinuxAudioRuntime::openPulseDirectory()<0,"Reject non-private Pulse directory");
    fs::remove(root/"runtime/pulse");fs::create_directory_symlink(root/"private",root/"runtime/pulse");
    require(LinuxAudioRuntime::openPulseDirectory()<0,"Reject Pulse directory symlink");
    fs::remove(root/"runtime/pulse");chmod((root/"runtime").c_str(),0755);
    require(LinuxAudioRuntime::openPulseDirectory()<0,"Reject non-private session runtime directory");
    fs::create_directory_symlink(root/"private",root/"runtime-link");
    setenv("XDG_RUNTIME_DIR",(root/"runtime-link").c_str(),1);
    require(LinuxAudioRuntime::openPulseDirectory()<0,"Reject session directory symlink");
    std::cout<<"Private Pulse runtime selection and symlink/permission rejection passed\n";
}
