#pragma once

#include <cstdint>

#ifdef _WIN32
#include <windows.h>
#endif

namespace WindowsArmPolicy {

// PE machine identifiers (IMAGE_FILE_MACHINE_*) and SYSTEM_INFO processor
// architecture values, kept portable so the policy can be tested on any host.
inline constexpr bool armMachine(std::uint16_t machine) {
    switch (machine) {
        case 0x01C0: // ARM
        case 0x01C2: // THUMB
        case 0x01C4: // ARMNT
        case 0xAA64: // ARM64
        case 0xA641: // ARM64EC
        case 0xA64E: // ARM64X
            return true;
        default:
            return false;
    }
}

inline constexpr bool unsupported(bool nativeArmBuild, bool nativeMachineKnown,
                                  std::uint16_t nativeMachine,
                                  std::uint16_t legacyArchitecture) {
    return nativeArmBuild || (nativeMachineKnown
        ? armMachine(nativeMachine)
        : legacyArchitecture == 5 || legacyArchitecture == 12); // ARM, ARM64
}

#ifdef _WIN32
inline constexpr int unsupportedExitCode = 1;

inline bool isUnsupportedHost() {
#if defined(_M_ARM) || defined(_M_ARM64) || defined(_M_ARM64EC) || defined(__arm__) || defined(__aarch64__)
    return true;
#else
    // IsWow64Process2 reports the actual host architecture, even when the
    // process is x86/x64 under ARM64 emulation. GetNativeSystemInfo can report
    // the emulated architecture, so only use it as an older-OS fallback.
    using QueryNativeMachine = BOOL (WINAPI*)(HANDLE, USHORT*, USHORT*);
    const HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    const auto query = kernel
        ? reinterpret_cast<QueryNativeMachine>(GetProcAddress(kernel, "IsWow64Process2"))
        : nullptr;
    USHORT processMachine = 0;
    USHORT nativeMachine = 0;
    if (query && query(GetCurrentProcess(), &processMachine, &nativeMachine) && nativeMachine != 0)
        return unsupported(false, true, nativeMachine, 0);

    SYSTEM_INFO info{};
    GetNativeSystemInfo(&info);
    return unsupported(false, false, 0, info.wProcessorArchitecture);
#endif
}

inline bool allowStartup() {
    if (!isUnsupportedHost()) return true;
    MessageBoxW(nullptr,
        L"Dorfplatformer Timetravel does not support Windows on ARM. "
        L"The game cannot run on ARM-based Windows devices, including through x86/x64 emulation.\n\n"
        L"Please use an x86/x64 Windows PC (Intel or AMD), or a supported mobile device (Android or iOS).",
        L"Unsupported Windows architecture",
        MB_OK | MB_ICONWARNING | MB_TASKMODAL);
    return false;
}
#endif

} // namespace WindowsArmPolicy
