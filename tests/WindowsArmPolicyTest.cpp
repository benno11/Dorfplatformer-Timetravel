#include "WindowsArmPolicy.h"

// IMAGE_FILE_MACHINE values returned by IsWow64Process2; the native machine,
// not the machine of the emulated process, determines compatibility.
static_assert(WindowsArmPolicy::unsupported(false, true, 0xAA64, 0)); // ARM64 host, emulated x86
static_assert(WindowsArmPolicy::unsupported(false, true, 0xAA64, 9)); // ARM64 host, emulated x64
static_assert(WindowsArmPolicy::unsupported(false, true, 0x01C0, 0)); // ARM
static_assert(WindowsArmPolicy::unsupported(false, true, 0x01C2, 0)); // Thumb
static_assert(WindowsArmPolicy::unsupported(false, true, 0x01C4, 0)); // ARMNT
static_assert(WindowsArmPolicy::unsupported(false, true, 0xA641, 9)); // ARM64EC
static_assert(WindowsArmPolicy::unsupported(false, true, 0xA64E, 9)); // ARM64X
static_assert(!WindowsArmPolicy::unsupported(false, true, 0x014C, 0)); // x86
static_assert(!WindowsArmPolicy::unsupported(false, true, 0x8664, 9)); // x64

// Native API unavailable: use the processor architecture fallback.
static_assert(WindowsArmPolicy::unsupported(false, false, 0, 5)); // ARM
static_assert(WindowsArmPolicy::unsupported(false, false, 0, 12)); // ARM64
static_assert(!WindowsArmPolicy::unsupported(false, false, 0, 0)); // x86
static_assert(!WindowsArmPolicy::unsupported(false, false, 0, 9)); // x64
static_assert(!WindowsArmPolicy::unsupported(false, true, 0x8664, 12)); // native API takes precedence
static_assert(WindowsArmPolicy::unsupported(true, false, 0, 9)); // native ARM build, even on query failure

int main() { return 0; }
