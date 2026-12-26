#include "DataExecutionProtection.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstring>
#if DF_X86_NX && defined(__linux__) && !defined(__ANDROID__)
#include <sys/wait.h>
#include <sys/resource.h>
#include <csignal>
#endif

int main() {
    if (!DataExecutionProtection::required) return 0;
    const char* error=DataExecutionProtection::verifyDefaults();
    if (error) { std::fprintf(stderr,"%s\n",error);return 1; }
#if DF_X86_NX
    unsigned char stack=1;
    assert(DataExecutionProtection::dataPageIsNx(&stack));
#endif
#if DF_X86_NX && defined(__linux__) && !defined(__ANDROID__)
    // Confirm hardware enforcement, rather than only trusting mapping flags.
    const pid_t fault=fork();
    assert(fault>=0);
    if (!fault) {
        const rlimit noCore{0,0};
        setrlimit(RLIMIT_CORE,&noCore);
        auto* data=static_cast<unsigned char*>(mmap(nullptr,4096,PROT_READ|PROT_WRITE,
            MAP_PRIVATE|MAP_ANONYMOUS,-1,0));
        assert(data!=MAP_FAILED);
        // A single x86 RET instruction would return harmlessly if executable.
        data[0]=0xc3;
        reinterpret_cast<void(*)()>(data)();
        _exit(2);
    }
    int faultStatus=0;
    assert(waitpid(fault,&faultStatus,0)==fault && WIFSIGNALED(faultStatus) && WTERMSIG(faultStatus)==SIGSEGV);
    const pid_t child=fork();
    assert(child>=0);
    if (!child) {
        const char* error=DataExecutionProtection::protectGame();
        if (error) { std::fprintf(stderr,"%s\n",error);_exit(1); }
        const size_t page=static_cast<size_t>(sysconf(_SC_PAGESIZE));
        const size_t bytes=page*2;
        void* data=mmap(nullptr,bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
        assert(data!=MAP_FAILED);
        std::memset(data,0x5a,bytes);
        assert(DataExecutionProtection::dataRangeIsNx(data,bytes));
        errno=0;
        assert(mmap(nullptr,bytes,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0)==MAP_FAILED && errno==EPERM);
        errno=0;
        assert(mprotect(data,bytes,PROT_READ|PROT_WRITE|PROT_EXEC)==-1 && errno==EPERM);
#ifdef __NR_pkey_mprotect
        errno=0;
        assert(syscall(__NR_pkey_mprotect,data,bytes,PROT_READ|PROT_WRITE|PROT_EXEC,0)==-1 && errno==EPERM);
#endif
        errno=0;
        assert(personality(READ_IMPLIES_EXEC)==-1 && errno==EPERM);
        assert(personality(0xffffffffUL)>=0);
        // Legal data protection changes and legitimate RX mappings still work.
        assert(mprotect(data,bytes,PROT_READ)==0 && DataExecutionProtection::dataPageIsNx(data));
        assert(mprotect(data,bytes,PROT_READ|PROT_WRITE)==0 && DataExecutionProtection::dataPageIsNx(data));
        assert(mprotect(data,bytes,PROT_READ|PROT_EXEC)==0 && !DataExecutionProtection::dataPageIsNx(data));
        assert(mprotect(data,page,PROT_READ|PROT_WRITE)==0);
        assert(DataExecutionProtection::dataRangeIsNx(data,page));
        assert(!DataExecutionProtection::dataRangeIsNx(data,bytes));
        assert(munmap(data,bytes)==0);
#ifdef __NR_shmat
        errno=0;
        assert(syscall(__NR_shmat,-1,nullptr,SHM_EXEC)==-1 && errno==EPERM);
#endif
        _exit(0);
    }
    int status=0;
    assert(waitpid(child,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==0);
#endif
    std::puts("NX data-page verification passed; desktop Linux W^X guard tested where applicable.");
}
