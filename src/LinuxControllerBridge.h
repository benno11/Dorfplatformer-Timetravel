#pragma once
#if defined(__linux__) && !defined(__ANDROID__)
#include <sys/types.h>
namespace LinuxControllerBridge {
// One-way snapshot channel from the unsandboxed supervisor to the game.
bool createChannel(int (&sockets)[2]);
void beginChild(int socket);
bool active();
bool ready();
bool poll(); // true when the virtual device topology changed
void shutdown();
pid_t waitForChild(pid_t child,int& status,int socket);
}
#else
namespace LinuxControllerBridge {
inline bool active(){return false;}
inline bool ready(){return false;}
inline bool poll(){return false;}
inline void shutdown(){}
}
#endif
