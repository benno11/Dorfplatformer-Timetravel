#include "LinuxControllerAccess.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cerrno>
#include <linux/landlock.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>

using namespace LinuxControllerAccess;
template<class Bits> void setBit(Bits& bits,unsigned code){bits[code/wordBits]|=1UL<<(code%wordBits);}
int main() {
    KeyBits xbox{};
    setBit(xbox, BTN_SOUTH); setBit(xbox, BTN_EAST); setBit(xbox, BTN_NORTH);
    setBit(xbox, BTN_WEST); setBit(xbox, BTN_TL); setBit(xbox, BTN_TR);
    setBit(xbox, BTN_START); setBit(xbox, KEY_RECORD);
    RelBits noRelative{};
    assert(isController(xbox,noRelative));

    KeyBits keyboard{};
    setBit(keyboard,KEY_A); setBit(keyboard,KEY_ENTER);
    assert(!isController(keyboard,noRelative));
    KeyBits hybrid=xbox; setBit(hybrid,KEY_A);
    assert(!isController(hybrid,noRelative));
    KeyBits mouse{}; setBit(mouse,BTN_LEFT);
    RelBits relative{}; setBit(relative,REL_X); setBit(relative,REL_Y);
    assert(!isController(mouse,relative));
    assert(!isController(xbox,relative));
    KeyBits joystick{}; setBit(joystick,BTN_TRIGGER);
    assert(isController(joystick,noRelative));
    assert(!isController(KeyBits{},noRelative));

    namespace fs=std::filesystem;
    const auto root=fs::temp_directory_path()/("df-controller-test-"+std::to_string(getpid()));
    fs::create_directory(root);
    struct Cleanup { fs::path path; ~Cleanup(){std::error_code e;fs::remove_all(path,e);} } cleanup{root};
    std::ofstream(root/"event19")<<"gamepad";
    std::ofstream(root/"event20")<<"keyboard";
    std::ofstream(root/"event21")<<"gamepad";
    std::ofstream(root/"js0")<<"gamepad";
    std::ofstream(root/"event-other")<<"gamepad";
    fs::create_symlink(root/"event19",root/"event22");
    auto fixtureProbe=[](int fd) {
        char data[8]{};
        return read(fd,data,7)==7 && std::string(data)=="gamepad";
    };
    int grantCount=0;
    const auto paths=collect(root,[&](int fd,const fs::path& path) {
        struct stat st{};assert(fstat(fd,&st)==0);
        ++grantCount;
        return path.filename()!="event21";
    },fixtureProbe);
    assert(grantCount==2&&paths==(root/"event19").string());
    assert(collect(root,[](int,const fs::path&){assert(false);return true;},isEvdevController).empty());

#if defined(SYS_landlock_create_ruleset)
    // Old policy denies both devices; new policy admits only the gamepad.
    const int abi=syscall(SYS_landlock_create_ruleset,nullptr,0,LANDLOCK_CREATE_RULESET_VERSION);
    if(abi>=3) {
        for(bool patched:{false,true}) {
            const pid_t child=fork();assert(child>=0);
            if(child==0) {
                landlock_ruleset_attr rules{};
                rules.handled_access_fs=LANDLOCK_ACCESS_FS_READ_FILE|LANDLOCK_ACCESS_FS_WRITE_FILE;
                const int policy=syscall(SYS_landlock_create_ruleset,&rules,sizeof(rules),0);
                assert(policy>=0);
                if(patched) {
                    const auto granted=collect(root,[&](int fd,const fs::path& path) {
                        if(path.filename()!="event19")return false;
                        landlock_path_beneath_attr rule{};
                        rule.allowed_access=rules.handled_access_fs;
                        rule.parent_fd=fd;
                        return syscall(SYS_landlock_add_rule,policy,LANDLOCK_RULE_PATH_BENEATH,&rule,0)==0;
                    },fixtureProbe);
                    assert(granted==(root/"event19").string());
                }
                assert(prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0)==0);
                assert(syscall(SYS_landlock_restrict_self,policy,0)==0);close(policy);
                const int controller=open((root/"event19").c_str(),O_RDONLY);
                assert((controller>=0)==patched);
                if(controller>=0)close(controller);else assert(errno==EACCES);
                assert(open((root/"event20").c_str(),O_RDONLY)<0&&errno==EACCES);
                assert(open((root/"event21").c_str(),O_RDONLY)<0&&errno==EACCES);
                _exit(0);
            }
            int status=0;assert(waitpid(child,&status,0)==child);
            assert(WIFEXITED(status)&&WEXITSTATUS(status)==0);
        }
        std::cout<<"Native Landlock controller access regression passed\n";
    } else std::cout<<"Native Landlock test skipped: ABI 3 unavailable\n";
#endif
    std::cout<<"Linux controller node selection and keyboard/mouse/symlink exclusion passed\n";
}
