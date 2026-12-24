#pragma once
// NX is a page permission owned by the OS, not a C++ allocator flag.
// All ordinary heap, stack and writable data allocations must be non-executable.
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstdlib>

#if defined(_M_IX86) || defined(_M_X64) || defined(__i386__) || defined(__x86_64__)
#define DF_X86_NX 1
#else
#define DF_X86_NX 0
#endif

#if DF_X86_NX
#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <cpuid.h>
#if !defined(__ANDROID__)
#include <cstddef>
#include <cerrno>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/mman.h>
#include <sys/personality.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/shm.h>
#include <unistd.h>
#include <vector>
#endif
#elif defined(__APPLE__)
#include <cpuid.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#endif
#endif

namespace DataExecutionProtection {
inline constexpr bool required = DF_X86_NX != 0;

#if DF_X86_NX
inline bool cpuSupportsNx() noexcept {
#if defined(_WIN32)
    return IsProcessorFeaturePresent(PF_NX_ENABLED) != FALSE;
#elif defined(__linux__) || defined(__APPLE__)
    unsigned a=0,b=0,c=0,d=0;
    return __get_cpuid(0x80000001u,&a,&b,&c,&d) && (d & (1u<<20));
#else
    return false;
#endif
}

inline bool dataRangeIsNx(const void* pointer, std::size_t bytes) noexcept {
    if (!bytes) return true;
    auto address=reinterpret_cast<std::uintptr_t>(pointer);
    if (!address || bytes-1>UINTPTR_MAX-address) return false;
    const auto last=address+bytes-1;
#if defined(_WIN32)
    for (;;) {
        MEMORY_BASIC_INFORMATION region{};
        if (!VirtualQuery(reinterpret_cast<const void*>(address),&region,sizeof(region)) ||
            region.State!=MEM_COMMIT) return false;
        const DWORD protection=region.Protect & 0xffu;
        if (protection!=PAGE_READONLY && protection!=PAGE_READWRITE && protection!=PAGE_WRITECOPY)
            return false;
        const auto base=reinterpret_cast<std::uintptr_t>(region.BaseAddress);
        if (address<base || address-base>=region.RegionSize) return false;
        if (last-base<region.RegionSize) return true;
        address=base+region.RegionSize;
    }
#elif defined(__linux__)
    // Check the whole buffer against the kernel's actual mapping permissions.
    std::FILE* maps=std::fopen("/proc/self/maps","r");
    if (!maps) return false;
    char line[512], permissions[5];
    unsigned long long first,end;
    bool nx=false;
    while (std::fgets(line,sizeof(line),maps)) {
        if (std::sscanf(line,"%llx-%llx %4s",&first,&end,permissions)!=3 || end<=address) continue;
        if (first>address || permissions[0]!='r' || permissions[2]=='x') break;
        if (last<end) { nx=true;break; }
        address=static_cast<std::uintptr_t>(end);
    }
    std::fclose(maps);
    return nx;
#elif defined(__APPLE__)
    for (;;) {
        mach_vm_address_t base=address;
        mach_vm_size_t size=0;
        vm_region_basic_info_data_64_t region{};
        mach_msg_type_number_t count=VM_REGION_BASIC_INFO_COUNT_64;
        mach_port_t object=MACH_PORT_NULL;
        const auto result=mach_vm_region(mach_task_self(),&base,&size,VM_REGION_BASIC_INFO_64,
            reinterpret_cast<vm_region_info_t>(&region),&count,&object);
        if (object!=MACH_PORT_NULL) mach_port_deallocate(mach_task_self(),object);
        if (result!=KERN_SUCCESS || address<base || address-base>=size ||
            !(region.protection & VM_PROT_READ) || (region.protection & VM_PROT_EXECUTE)) return false;
        if (last-base<size) return true;
        address=static_cast<std::uintptr_t>(base+size);
    }
#else
    return false;
#endif
}
inline bool dataPageIsNx(const void* pointer) noexcept { return dataRangeIsNx(pointer,1); }

#if defined(__linux__) && !defined(__ANDROID__)
// Linux desktop only: deny any new simultaneous writable/executable mapping.
// Explicit RX mappings and W -> RX transitions remain available for drivers
// that compile shaders or otherwise generate legitimate native code.
inline bool installWxGuard() {
    static bool installed=false;
    if (installed) return true;
    if (prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0)!=0) return false;
    std::vector<sock_filter> filter;
    auto stmt=[&](unsigned short code,unsigned k){filter.push_back(BPF_STMT(code,k));};
    auto jump=[&](unsigned short code,unsigned k,unsigned char yes,unsigned char no){
        filter.push_back(BPF_JUMP(code,k,yes,no));
    };
    constexpr unsigned denied=SECCOMP_RET_ERRNO|EPERM;
    stmt(BPF_LD|BPF_W|BPF_ABS,offsetof(seccomp_data,arch));
#if defined(__x86_64__)
    constexpr unsigned arch=AUDIT_ARCH_X86_64;
#else
    constexpr unsigned arch=AUDIT_ARCH_I386;
#endif
    jump(BPF_JMP|BPF_JEQ|BPF_K,arch,1,0);
    stmt(BPF_RET|BPF_K,SECCOMP_RET_KILL_PROCESS);
    stmt(BPF_LD|BPF_W|BPF_ABS,offsetof(seccomp_data,nr));
#if defined(__x86_64__)
    // Reject the alternate x32 syscall ABI.
    jump(BPF_JMP|BPF_JSET|BPF_K,0x40000000u,0,1);
    stmt(BPF_RET|BPF_K,SECCOMP_RET_KILL_PROCESS);
#endif
    [[maybe_unused]] auto deny=[&](unsigned syscallNumber) {
        jump(BPF_JMP|BPF_JEQ|BPF_K,syscallNumber,0,1);
        stmt(BPF_RET|BPF_K,denied);
    };
    auto denyWx=[&](unsigned syscallNumber) {
        jump(BPF_JMP|BPF_JEQ|BPF_K,syscallNumber,0,4);
        stmt(BPF_LD|BPF_W|BPF_ABS,offsetof(seccomp_data,args[2]));
        stmt(BPF_ALU|BPF_AND|BPF_K,PROT_WRITE|PROT_EXEC);
        jump(BPF_JMP|BPF_JEQ|BPF_K,PROT_WRITE|PROT_EXEC,0,1);
        stmt(BPF_RET|BPF_K,denied);
        // Keep checking syscall numbers after unmatched arguments.
        stmt(BPF_LD|BPF_W|BPF_ABS,offsetof(seccomp_data,nr));
    };
#if defined(__i386__)
    // Legacy i386 mmap takes a pointer to arguments that BPF cannot inspect.
    // Modern libc uses mmap2 with the protection argument in a register.
    deny(__NR_mmap);
    denyWx(__NR_mmap2);
#else
    denyWx(__NR_mmap);
#endif
    denyWx(__NR_mprotect);
#ifdef __NR_pkey_mprotect
    denyWx(__NR_pkey_mprotect);
#endif
    // Freeze the verified personality, allowing the conventional query only.
    jump(BPF_JMP|BPF_JEQ|BPF_K,__NR_personality,0,4);
    stmt(BPF_LD|BPF_W|BPF_ABS,offsetof(seccomp_data,args[0]));
    jump(BPF_JMP|BPF_JEQ|BPF_K,0xffffffffu,1,0);
    stmt(BPF_RET|BPF_K,denied);
    stmt(BPF_RET|BPF_K,SECCOMP_RET_ALLOW);
#ifdef __NR_shmat
    jump(BPF_JMP|BPF_JEQ|BPF_K,__NR_shmat,0,3);
    stmt(BPF_LD|BPF_W|BPF_ABS,offsetof(seccomp_data,args[2]));
    jump(BPF_JMP|BPF_JSET|BPF_K,SHM_EXEC,0,1);
    stmt(BPF_RET|BPF_K,denied);
    stmt(BPF_LD|BPF_W|BPF_ABS,offsetof(seccomp_data,nr));
#endif
#if defined(__i386__) && defined(__NR_ipc)
    // Multiplexed i386 SysV IPC: SHMAT is operation 21, shmflg is args[2].
    jump(BPF_JMP|BPF_JEQ|BPF_K,__NR_ipc,0,6);
    stmt(BPF_LD|BPF_W|BPF_ABS,offsetof(seccomp_data,args[0]));
    stmt(BPF_ALU|BPF_AND|BPF_K,0xffff);
    jump(BPF_JMP|BPF_JEQ|BPF_K,21,0,3);
    stmt(BPF_LD|BPF_W|BPF_ABS,offsetof(seccomp_data,args[2]));
    jump(BPF_JMP|BPF_JSET|BPF_K,SHM_EXEC,0,1);
    stmt(BPF_RET|BPF_K,denied);
#endif
    stmt(BPF_RET|BPF_K,SECCOMP_RET_ALLOW);
    sock_fprog program{static_cast<unsigned short>(filter.size()),filter.data()};
    installed=syscall(__NR_seccomp,SECCOMP_SET_MODE_FILTER,SECCOMP_FILTER_FLAG_TSYNC,&program)==0;
    return installed;
}
#endif
#else
inline bool dataRangeIsNx(const void*,std::size_t) noexcept { return true; }
inline bool dataPageIsNx(const void*) noexcept { return true; }
#endif

// Return a static diagnostic on failure. No game assets should be loaded until
// these checks pass. On non-x86 platforms existing OS hardening is unchanged.
inline const char* verifyDefaults() noexcept {
#if DF_X86_NX
    if (!cpuSupportsNx()) return "Hardware/OS NX support is unavailable.";
#if defined(_WIN32) && (defined(_M_IX86) || defined(__i386__))
    // x64 has mandatory DEP. The x86 process requests permanent DEP and
    // disables legacy ATL thunk emulation before reading any game data.
    (void)SetProcessDEPPolicy(PROCESS_DEP_ENABLE|PROCESS_DEP_DISABLE_ATL_THUNK_EMULATION);
    DWORD flags=0; BOOL permanent=FALSE;
    if (!GetProcessDEPPolicy(GetCurrentProcess(),&flags,&permanent) ||
        !(flags&PROCESS_DEP_ENABLE) || !permanent)
        return "Permanent Windows DEP could not be verified.";
#elif defined(__linux__) && !defined(__ANDROID__)
    const int flags=personality(0xffffffffUL);
    if (flags<0) return "Linux process memory personality could not be verified.";
    if ((flags&READ_IMPLIES_EXEC) && personality(static_cast<unsigned long>(flags&~READ_IMPLIES_EXEC))<0)
        return "Linux READ_IMPLIES_EXEC could not be disabled.";
#endif
    unsigned char stack=0;
    static volatile unsigned char writableData=1;
    auto* heap=std::malloc(4096);
    if (!heap) return "Unable to allocate the NX verification buffer.";
    *static_cast<unsigned char*>(heap)=0;
    const bool nx=dataPageIsNx(&stack) && dataPageIsNx(const_cast<const unsigned char*>(&writableData)) && dataPageIsNx(heap);
    std::free(heap);
    if (!nx) return "Stack, heap or writable data has executable or unverifiable page permissions.";
#endif
    return nullptr;
}

inline const char* protectGame() {
    if (const char* error=verifyDefaults()) return error;
#if DF_X86_NX && defined(__linux__) && !defined(__ANDROID__)
    if (!installWxGuard()) return "Linux W^X memory policy could not be installed.";
#endif
    return nullptr;
}
} // namespace DataExecutionProtection
